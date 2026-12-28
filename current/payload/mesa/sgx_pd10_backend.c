/* SPDX-License-Identifier: MIT */
/* PD10 (MT6575 SGX531 0x01160000 rev 0x00010100) kernel backend for
 * Mesa Gallium sgx winsys (implements sgxws_kif over pd10-sgx-uapi.h). */
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include "sgxws.h"
#include "sgx_frame.h"
#include "pd10-sgx-uapi.h"

struct pd10_kif_bo {
 struct sgxws_bo *bo;
 uint32_t handle;
 uint32_t size;
 uint32_t gpu_va;
 void *cpu;
 bool is_suballoc;
 struct pd10_kif_bo *next;
};

struct pd10_pool {
 uint32_t handle;
 uint32_t raw_size;
 uint32_t raw_va;
 void *raw_cpu;
 uint32_t base_va;
 void *base_cpu;
 uint32_t cap;
 uint32_t used;
};

struct pd10_kif_dev {
 struct sgxws_dev base;
 int fd;
 struct pd10_kif_bo *bos;
 struct pd10_pool pds_pix_pool;
 struct pd10_pool pds_vtx_pool;
 struct pd10_pool usse_pool;
 uint32_t ta_scratch_handle;
 uint32_t ta_scratch_size;
 uint32_t ta_scratch_va;
 void *ta_scratch_cpu;
};

static struct pd10_kif_dev *g_pd10_kd = NULL;

static struct pd10_kif_dev *pd10_dev(struct sgxws_dev *d) {
 return (struct pd10_kif_dev *)d;
}

static int pd10_xioctl(int fd, unsigned long req, void *arg) {
 int r;
 do {
  r = ioctl(fd, req, arg);
 } while (r == -1 && errno == EINTR);
 return r == -1 ? -errno : 0;
}

static void pd10_dev_destroy(struct sgxws_dev *d) {
 struct pd10_kif_dev *kd = pd10_dev(d);
 struct pd10_kif_bo *kb = kd->bos;
 while (kb) {
  struct pd10_kif_bo *next = kb->next;
  if (!kb->is_suballoc && kb->cpu) munmap(kb->cpu, kb->size);
  free(kb);
  kb = next;
 }
 if (kd->pds_pix_pool.raw_cpu) munmap(kd->pds_pix_pool.raw_cpu, kd->pds_pix_pool.raw_size);
 if (kd->pds_vtx_pool.raw_cpu) munmap(kd->pds_vtx_pool.raw_cpu, kd->pds_vtx_pool.raw_size);
 if (kd->usse_pool.raw_cpu) munmap(kd->usse_pool.raw_cpu, kd->usse_pool.raw_size);
 if (kd->ta_scratch_cpu) munmap(kd->ta_scratch_cpu, kd->ta_scratch_size);
 free(d);
}

static int pd10_pool_alloc(struct pd10_kif_dev *kd, struct pd10_pool *pool,
                           uint32_t raw_size, uint32_t window,
                           uint32_t size, uint32_t align,
                           uint32_t *out_va, void **out_cpu) {
 if (!pool->handle) {
  struct drm_pd10_sgx_bo_create req;
  memset(&req, 0, sizeof(req));
  req.size = raw_size;
  int rc = pd10_xioctl(kd->fd, DRM_IOCTL_PD10_SGX_BO_CREATE, &req);
  if (rc) return rc;
  struct drm_pd10_sgx_bo_mmap mreq;
  memset(&mreq, 0, sizeof(mreq));
  mreq.version = PD10_SGX_ABI;
  mreq.handle = req.handle;
  rc = pd10_xioctl(kd->fd, DRM_IOCTL_PD10_SGX_BO_MMAP, &mreq);
  if (rc) return rc;
  void *p = mmap(NULL, req.size, PROT_READ | PROT_WRITE, MAP_SHARED,
                 kd->fd, (off_t)mreq.offset);
  if (p == MAP_FAILED) return -errno;
  uint32_t aligned_va = (req.gpu_va + window - 1U) & ~(window - 1U);
  uint32_t shift = aligned_va - req.gpu_va;
  pool->handle = req.handle;
  pool->raw_size = req.size;
  pool->raw_va = req.gpu_va;
  pool->raw_cpu = p;
  pool->base_va = aligned_va;
  pool->base_cpu = (uint8_t *)p + shift;
  pool->cap = req.size > shift ? req.size - shift : 0;
  if (pool->cap > window) pool->cap = window;
  pool->used = 0;
 }
 uint32_t a = align > 64U ? align : 64U;
 uint32_t off = (pool->used + a - 1U) & ~(a - 1U);
 uint32_t sz = size ? size : 4096U;
 if (off > pool->cap || sz > pool->cap - off) return -ENOMEM;
 pool->used = off + sz;
 *out_va = pool->base_va + off;
 *out_cpu = (uint8_t *)pool->base_cpu + off;
 return 0;
}

static struct pd10_kif_bo *pd10_find_bo(struct pd10_kif_dev *kd,
                                        const struct sgxws_bo *bo) {
 if (!kd || !bo) return NULL;
 for (struct pd10_kif_bo *kb = kd->bos; kb; kb = kb->next) {
  if (kb->bo == bo || (bo->va && kb->gpu_va == bo->va))
   return kb;
 }
 return NULL;
}

static int pd10_bo_alloc(struct sgxws_dev *d, struct sgxws_bo *bo,
                         enum sgx_heap heap, uint32_t attribs, uint32_t size,
                         uint32_t align) {
 (void)attribs;
 struct pd10_kif_dev *kd = pd10_dev(d);
 if (heap == SGX_HEAP_PDSPIXEL || heap == SGX_HEAP_PDSVERTEX ||
     heap == SGX_HEAP_PIXSHADER || heap == SGX_HEAP_VTXSHADER) {
  bool is_pds = (heap == SGX_HEAP_PDSPIXEL || heap == SGX_HEAP_PDSVERTEX);
  struct pd10_pool *pool = (heap == SGX_HEAP_PDSPIXEL) ? &kd->pds_pix_pool :
                           (heap == SGX_HEAP_PDSVERTEX) ? &kd->pds_vtx_pool : &kd->usse_pool;
  uint32_t raw_sz = is_pds ? 0x400000U : 0x100000U;
  uint32_t win_sz = is_pds ? 0x200000U : 0x80000U;
  uint32_t va = 0;
  void *cpu = NULL;
  int rc = pd10_pool_alloc(kd, pool, raw_sz, win_sz, size, align, &va, &cpu);
  if (rc) {
   fprintf(stderr, "[sgx_pd10] pool_alloc heap=%d size=%u rc=%d\n",
           (int)heap, size, rc);
   return rc;
  }
  struct pd10_kif_bo *kb = calloc(1, sizeof(*kb));
  if (!kb) return -ENOMEM;
  kb->bo = bo;
  kb->handle = pool->handle;
  kb->size = size ? size : 4096U;
  kb->gpu_va = va;
  kb->cpu = cpu;
  kb->is_suballoc = true;
  kb->next = kd->bos;
  kd->bos = kb;
  if (is_pds) {
   d->heap_base[heap] = pool->base_va;
  } else {
   d->heap_base[SGX_HEAP_PIXSHADER] = pool->base_va;
   d->heap_base[SGX_HEAP_VTXSHADER] = pool->base_va;
  }
  bo->va = kb->gpu_va;
  bo->map = kb->cpu;
  return 0;
 }
 struct drm_pd10_sgx_bo_create req;
 memset(&req, 0, sizeof(req));
 req.size = size ? size : 4096U;
 int rc = pd10_xioctl(kd->fd, DRM_IOCTL_PD10_SGX_BO_CREATE, &req);
 if (rc) {
  fprintf(stderr, "[sgx_pd10] bo_create heap=%d size=%u rc=%d\n",
          (int)heap, req.size, rc);
  return rc;
 }

 struct pd10_kif_bo *kb = calloc(1, sizeof(*kb));
 if (!kb) return -ENOMEM;
 kb->bo = bo;
 kb->handle = req.handle;
 kb->size = req.size;
 kb->gpu_va = req.gpu_va;

 struct drm_pd10_sgx_bo_mmap mreq;
 memset(&mreq, 0, sizeof(mreq));
 mreq.version = PD10_SGX_ABI;
 mreq.handle = req.handle;
 rc = pd10_xioctl(kd->fd, DRM_IOCTL_PD10_SGX_BO_MMAP, &mreq);
 if (rc) {
  fprintf(stderr, "[sgx_pd10] bo_mmap heap=%d handle=%u rc=%d\n",
          (int)heap, req.handle, rc);
  free(kb);
  return rc;
 }
 void *p = mmap(NULL, kb->size, PROT_READ | PROT_WRITE, MAP_SHARED,
                kd->fd, (off_t)mreq.offset);
 if (p == MAP_FAILED) {
  int err = -errno;
  fprintf(stderr, "[sgx_pd10] mmap heap=%d size=%u err=%d\n",
          (int)heap, kb->size, err);
  free(kb);
  return err;
 }
 kb->cpu = p;

 if ((heap == SGX_HEAP_PIXSHADER || heap == SGX_HEAP_VTXSHADER) &&
     d->heap_base[heap] == 0x00400000U) {
  d->heap_base[heap] = kb->gpu_va & ~0x7FFFFU;
 }
 if ((heap == SGX_HEAP_PDSPIXEL || heap == SGX_HEAP_PDSVERTEX) &&
     d->heap_base[heap] == 0x00400000U) {
  d->heap_base[heap] = kb->gpu_va & ~0xFFFFFU;
 }

 kb->next = kd->bos;
 kd->bos = kb;
 bo->va = kb->gpu_va;
 bo->map = kb->cpu;
 return 0;
}

static void pd10_bo_free(struct sgxws_dev *d, struct sgxws_bo *bo) {
 if (!d || !bo) return;
 struct pd10_kif_dev *kd = pd10_dev(d);
 struct pd10_kif_bo **pp = &kd->bos;
 while (*pp) {
  struct pd10_kif_bo *kb = *pp;
  if (kb->bo == bo) {
   *pp = kb->next;
   if (!kb->is_suballoc && kb->cpu) munmap(kb->cpu, kb->size);
   free(kb);
   break;
  }
  pp = &kb->next;
 }
 bo->map = NULL;
}

static int pd10_bo_import(struct sgxws_dev *d, struct sgxws_bo *bo,
                          int fd, uint32_t size) {
 (void)d; (void)bo; (void)fd; (void)size;
 return -ENOTSUP;
}

static int pd10_bo_export(struct sgxws_dev *d, const struct sgxws_bo *bo,
                          int *fd) {
 (void)d; (void)bo; (void)fd;
 return -ENOTSUP;
}

static int pd10_bo_kms_handle(const struct sgxws_bo *bo, uint32_t *handle) {
 if (!bo || !handle || !g_pd10_kd) return -EINVAL;
 struct pd10_kif_bo *kb = pd10_find_bo(g_pd10_kd, bo);
 if (!kb) return -ENOENT;
 *handle = kb->handle;
 return 0;
}

static int pd10_bo_wait(const struct sgxws_bo *bo, unsigned timeout_ms) {
 (void)bo; (void)timeout_ms;
 return 0;
}

static int pd10_code_upload(struct sgxws_dev *d, struct sgxws_bo *bo,
                            uint32_t off, uint32_t bytes) {
 (void)d; (void)bo; (void)off; (void)bytes;
 return 0;
}

static int pd10_code_reset(struct sgxws_dev *d, struct sgxws_bo *bo) {
 (void)d; (void)bo;
 return 0;
}

static int pd10_ctx_init(struct sgxws_ctx *ctx) {
 fprintf(stderr, "[sgx_pd10] ctx_init ctx=%p\n", (void *)ctx);
 return 0;
}

static void pd10_ctx_fini(struct sgxws_ctx *ctx) {
 (void)ctx;
}

static int pd10_rt_init(struct sgxws_ctx *ctx, struct sgxws_rt *rt) {
 fprintf(stderr, "[sgx_pd10] rt_init ctx=%p rt=%p\n", (void *)ctx, (void *)rt);
 return 0;
}

static void pd10_rt_fini(struct sgxws_ctx *ctx, struct sgxws_rt *rt) {
 (void)ctx; (void)rt;
}

static int pd10_kick(struct sgxws_ctx *c, uint32_t seq) {
 if (!c || !c->dev) return -EINVAL;
 struct pd10_kif_dev *kd = pd10_dev(c->dev);
 struct pd10_kif_bo *ta_bo = pd10_find_bo(kd, &c->vdm.bo);
 struct pd10_kif_bo *rt_bo = pd10_find_bo(kd, c->target.bo);
 uint32_t ta_handle = ta_bo ? ta_bo->handle : 0;
 int empty_vdm = 0;
 if (ta_bo && ta_bo->size < 0x320000U) {
  if (!kd->ta_scratch_handle) {
   struct drm_pd10_sgx_bo_create breq;
   memset(&breq, 0, sizeof(breq));
   breq.size = 0x320000U;
   if (pd10_xioctl(kd->fd, DRM_IOCTL_PD10_SGX_BO_CREATE, &breq) == 0) {
    struct drm_pd10_sgx_bo_mmap mreq;
    memset(&mreq, 0, sizeof(mreq));
    mreq.version = PD10_SGX_ABI;
    mreq.handle = breq.handle;
    if (pd10_xioctl(kd->fd, DRM_IOCTL_PD10_SGX_BO_MMAP, &mreq) == 0) {
     void *p = mmap(NULL, breq.size, PROT_READ | PROT_WRITE, MAP_SHARED,
                    kd->fd, (off_t)mreq.offset);
     if (p != MAP_FAILED) {
      kd->ta_scratch_handle = breq.handle;
      kd->ta_scratch_size = breq.size;
      kd->ta_scratch_va = breq.gpu_va;
      kd->ta_scratch_cpu = p;
     }
    }
   }
  }
  if (kd->ta_scratch_handle && kd->ta_scratch_cpu && ta_bo->cpu) {
   uint32_t vdm_off = 0;
   if (c->vdm_start >= c->vdm.bo.va && c->vdm_start < c->vdm.bo.va + ta_bo->size)
    vdm_off = c->vdm_start - c->vdm.bo.va;
   uint32_t avail = ta_bo->size > vdm_off ? ta_bo->size - vdm_off : 0;
   uint32_t max_copy = kd->ta_scratch_size > 0x10100U ? kd->ta_scratch_size - 0x10100U : 0;
   uint32_t copy_len = avail < max_copy ? avail : max_copy;
   memset(kd->ta_scratch_cpu, 0, kd->ta_scratch_size);
   if (copy_len)
    memcpy((uint8_t *)kd->ta_scratch_cpu + 0x10100U,
           (const uint8_t *)ta_bo->cpu + vdm_off, copy_len);
   const uint32_t *vdm_w = (const uint32_t *)((const uint8_t *)kd->ta_scratch_cpu + 0x10100U);
   fprintf(stderr, "[sgx_pd10] vdm_start=0x%x base=0x%x off=0x%x copy=%u vdm=%08x/%08x/%08x/%08x\n",
           c->vdm_start, c->vdm.bo.va, vdm_off, copy_len,
           copy_len >= 16 ? vdm_w[0] : 0, copy_len >= 16 ? vdm_w[1] : 0,
           copy_len >= 16 ? vdm_w[2] : 0, copy_len >= 16 ? vdm_w[3] : 0);
   empty_vdm = (copy_len < 16) ||
               (!vdm_w[0] && !vdm_w[1] && !vdm_w[2] && !vdm_w[3]);
   if (empty_vdm) {
    const uint32_t *all_w = (const uint32_t *)ta_bo->cpu;
    uint32_t n_words = ta_bo->size / 4U, nz_off = 0xffffffffU, nz_val = 0U;
    for (uint32_t wi = 0; wi < n_words; wi++) {
     if (all_w[wi]) { nz_off = wi * 4U; nz_val = all_w[wi]; break; }
    }
    fprintf(stderr, "[sgx_pd10] vdm_scan size=%u first_nz_off=0x%x val=0x%08x\n",
            ta_bo->size, nz_off, nz_val);
   }
   ta_handle = kd->ta_scratch_handle;
  }
 }
 struct drm_pd10_sgx_submit_job req;
 memset(&req, 0, sizeof(req));
 req.version = PD10_SGX_ABI;
 req.flags = (empty_vdm ? 0U : PD10_JOB_FLAG_TA) | PD10_JOB_FLAG_3D | PD10_JOB_FLAG_AUTO_RECOVER;
 req.ta_handle = empty_vdm ? 0U : ta_handle;
 req.rt_handle = rt_bo ? rt_bo->handle : 0;
 req.width = c->rt ? c->rt->w : 0;
 req.height = c->rt ? c->rt->h : 0;
 req.request_base = kd->ta_scratch_va ? (kd->ta_scratch_va & 0x0ff00000U) : (c->dev->heap_base[SGX_HEAP_GENERAL] & ~0xFFFFFU);
 req.pds_va = c->dev->heap_base[SGX_HEAP_PDSVERTEX] ? c->dev->heap_base[SGX_HEAP_PDSVERTEX] : (c->pds_pix.bo.va & ~0xFFFFFU);
 req.use0_va = c->dev->heap_base[SGX_HEAP_PIXSHADER];
 req.use10_va = c->dev->heap_base[SGX_HEAP_VTXSHADER];
 req.timeout_ms = 500;
 int rc = pd10_xioctl(kd->fd, DRM_IOCTL_PD10_SGX_SUBMIT_JOB, &req);
 fprintf(stderr, "[sgx_pd10] kick seq=%u ta=%u rt=%u %ux%u req=0x%x pds=0x%x u0=0x%x u10=0x%x rc=%d fence=%u\n",
         seq, req.ta_handle, req.rt_handle, req.width, req.height,
         req.request_base, req.pds_va, req.use0_va, req.use10_va, rc, req.fence);
 return rc;
}

static int pd10_wait_seq(struct sgxws_ctx *ctx, uint32_t seq,
                         unsigned int timeout_ms) {
 fprintf(stderr, "[sgx_pd10] wait_seq ctx=%p seq=%u timeout=%u\n",
         (void *)ctx, seq, timeout_ms);
 return 0;
}

static bool pd10_vis_ok(struct sgxws_dev *d) {
 (void)d;
 return true;
}

static void pd10_reset_probe(struct sgxws_ctx *ctx) {
 (void)ctx;
}

static int pd10_rendered(struct sgxws_dev *d) {
 (void)d;
 return 0;
}

static const struct sgxws_kif pd10_kif = {
 .dev_destroy = pd10_dev_destroy,
 .bo_alloc = pd10_bo_alloc,
 .bo_free = pd10_bo_free,
 .bo_import = pd10_bo_import,
 .bo_export = pd10_bo_export,
 .bo_kms_handle = pd10_bo_kms_handle,
 .bo_wait = pd10_bo_wait,
 .code_upload = pd10_code_upload,
 .code_reset = pd10_code_reset,
 .ctx_init = pd10_ctx_init,
 .ctx_fini = pd10_ctx_fini,
 .rt_init = pd10_rt_init,
 .rt_fini = pd10_rt_fini,
 .kick = pd10_kick,
 .wait_seq = pd10_wait_seq,
 .vis_ok = pd10_vis_ok,
 .reset_probe = pd10_reset_probe,
 .rendered = pd10_rendered,
};

struct sgxws_opts;
int sgxws_open_powervr_sgx(int fd, const struct sgxws_opts *opts,
                           struct sgxws_dev **out);

int sgxws_open_powervr_sgx(int fd, const struct sgxws_opts *opts,
                           struct sgxws_dev **out) {
 (void)opts;
 struct drm_pd10_sgx_param param;
 memset(&param, 0, sizeof(param));
 int rc = pd10_xioctl(fd, DRM_IOCTL_PD10_SGX_GET_PARAM, &param);
 fprintf(stderr, "[sgx_pd10] open fd=%d get_param rc=%d core=0x%08x rev=0x%08x\n",
         fd, rc, param.core_id, param.core_rev);
 if (rc) return rc;

 struct pd10_kif_dev *kd = calloc(1, sizeof(*kd));
 if (!kd) return -ENOMEM;
 kd->fd = fd;
 g_pd10_kd = kd;
 kd->base.kif = &pd10_kif;
 kd->base.info.core_id = param.core_id;
 kd->base.info.core_revision = param.core_rev;
 kd->base.info.rt_max_width = 2048;
 kd->base.info.rt_max_height = 2048;
 kd->base.info.rt_max_samples = 1;
 kd->base.heap_base[SGX_HEAP_GENERAL] = 0x00400000U;
 kd->base.heap_base[SGX_HEAP_PDSPIXEL] = 0x00400000U;
 kd->base.heap_base[SGX_HEAP_PDSVERTEX] = 0x00400000U;
 kd->base.heap_base[SGX_HEAP_PIXSHADER] = 0x00400000U;
 kd->base.heap_base[SGX_HEAP_VTXSHADER] = 0x00400000U;
 *out = &kd->base;
 return 0;
}

int sgxws_powervr_sgx_dev_create(int fd, const struct sgxws_dev_options *opts,
                                 struct sgxws_dev **out) {
 return sgxws_open_powervr_sgx(fd, (const struct sgxws_opts *)opts, out);
}
