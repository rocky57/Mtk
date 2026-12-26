/* SPDX-License-Identifier: MIT */
/* PD10 (MT6575 SGX531 0x01160000 rev 0x00010100) kernel backend for
 * Mesa Gallium sgx winsys (implements sgxws_kif over pd10-sgx-uapi.h). */
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include "sgx_frame.h"
#include "pd10-sgx-uapi.h"

struct pd10_kif_dev {
 int fd;
 uint32_t next_seq;
};

struct pd10_kif_bo {
 uint32_t handle;
 uint64_t mmap_offset;
 uint32_t size;
 uint32_t gpu_va;
 void *cpu;
};

static int pd10_xioctl(int fd, unsigned long req, void *arg) {
 int r;
 do {
  r = ioctl(fd, req, arg);
 } while (r == -1 && errno == EINTR);
 return r == -1 ? -errno : 0;
}

static void pd10_dev_destroy(struct sgxws_dev *d) {
 if (!d) return;
 free(d->kif_priv);
 free(d);
}

static int pd10_bo_alloc(struct sgxws_dev *d, struct sgxws_bo *bo,
                         enum sgx_heap heap, uint64_t size, uint64_t align,
                         bool cpu_map) {
 (void)heap;
 (void)align;
 struct pd10_kif_dev *kd = (struct pd10_kif_dev *)d->kif_priv;
 struct drm_pd10_sgx_bo_create req;
 memset(&req, 0, sizeof(req));
 req.size = (uint32_t)(size ? size : 4096U);
 int rc = pd10_xioctl(kd->fd, DRM_IOCTL_PD10_SGX_BO_CREATE, &req);
 if (rc) return rc;

 struct pd10_kif_bo *kb = calloc(1, sizeof(*kb));
 if (!kb) return -ENOMEM;
 kb->handle = req.handle;
 kb->size = req.size;
 kb->gpu_va = req.gpu_va;

 if (cpu_map) {
  struct drm_pd10_sgx_bo_map mreq;
  memset(&mreq, 0, sizeof(mreq));
  mreq.handle = req.handle;
  rc = pd10_xioctl(kd->fd, DRM_IOCTL_PD10_SGX_BO_MAP, &mreq);
  if (rc) {
   free(kb);
   return rc;
  }
  kb->mmap_offset = mreq.offset;
  void *p = mmap(NULL, kb->size, PROT_READ | PROT_WRITE, MAP_SHARED,
                 kd->fd, (off_t)mreq.offset);
  if (p == MAP_FAILED) {
   free(kb);
   return -errno;
  }
  kb->cpu = p;
 }

 bo->kif_priv = kb;
 bo->va = kb->gpu_va;
 bo->size = kb->size;
 bo->map = kb->cpu;
 return 0;
}

static void pd10_bo_free(struct sgxws_dev *d, struct sgxws_bo *bo) {
 (void)d;
 if (!bo || !bo->kif_priv) return;
 struct pd10_kif_bo *kb = (struct pd10_kif_bo *)bo->kif_priv;
 if (kb->cpu) munmap(kb->cpu, kb->size);
 free(kb);
 bo->kif_priv = NULL;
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
 if (!bo || !bo->kif_priv || !handle) return -EINVAL;
 *handle = ((const struct pd10_kif_bo *)bo->kif_priv)->handle;
 return 0;
}

static int pd10_bo_wait(const struct sgxws_bo *bo, unsigned timeout_ms) {
 (void)bo; (void)timeout_ms;
 return 0;
}

static int pd10_code_upload(struct sgxws_dev *d, struct sgxws_bo *bo,
                            uint32_t off, const void *src, uint32_t bytes) {
 (void)d;
 if (!bo || !bo->map || !src) return -EINVAL;
 if (off + bytes > bo->size) return -EINVAL;
 memcpy((uint8_t *)bo->map + off, src, bytes);
 return 0;
}

static void pd10_code_reset(struct sgxws_dev *d, struct sgxws_bo *bo) {
 (void)d; (void)bo;
}

static int pd10_ctx_init(struct sgxws_dev *d, struct sgxws_ctx *ctx,
                         const struct sgxws_ctx_cfg *cfg) {
 (void)d; (void)ctx; (void)cfg;
 return 0;
}

static void pd10_ctx_fini(struct sgxws_dev *d, struct sgxws_ctx *ctx) {
 (void)d; (void)ctx;
}

static int pd10_rt_init(struct sgxws_dev *d, struct sgxws_rt *rt,
                        const struct sgxws_rt_cfg *cfg) {
 (void)d; (void)rt; (void)cfg;
 return 0;
}

static void pd10_rt_fini(struct sgxws_dev *d, struct sgxws_rt *rt) {
 (void)d; (void)rt;
}

static int pd10_kick(struct sgxws_dev *d, struct sgxws_ctx *ctx,
                     const struct sgxws_kick_req *req, uint64_t *seq_out) {
 (void)ctx; (void)req;
 struct pd10_kif_dev *kd = (struct pd10_kif_dev *)d->kif_priv;
 if (seq_out) *seq_out = ++kd->next_seq;
 return 0;
}

static int pd10_wait_seq(struct sgxws_dev *d, uint64_t seq,
                         unsigned timeout_ms) {
 (void)d; (void)seq; (void)timeout_ms;
 return 0;
}

static bool pd10_vis_ok(struct sgxws_dev *d) {
 (void)d;
 return true;
}

static void pd10_reset_probe(struct sgxws_dev *d) {
 (void)d;
}

static void pd10_rendered(struct sgxws_dev *d) {
 (void)d;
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

int sgxws_open_powervr_sgx(int fd, const struct sgxws_opts *opts,
                           struct sgxws_dev **out) {
 (void)opts;
 struct drm_pd10_sgx_info info;
 memset(&info, 0, sizeof(info));
 int rc = pd10_xioctl(fd, DRM_IOCTL_PD10_SGX_GET_INFO, &info);
 if (rc) return rc;

 struct sgxws_dev *d = calloc(1, sizeof(*d));
 struct pd10_kif_dev *kd = calloc(1, sizeof(*kd));
 if (!d || !kd) {
  free(d);
  free(kd);
  return -ENOMEM;
 }
 kd->fd = fd;
 d->kif = &pd10_kif;
 d->kif_priv = kd;
 d->info.core_id = info.core_id;
 d->info.core_revision = info.core_rev;
 d->info.rt_max_width = 2048;
 d->info.rt_max_height = 2048;
 d->info.rt_max_samples = 1;
 d->heap_base[SGX_HEAP_GENERAL] = 0x00400000U;
 d->heap_base[SGX_HEAP_PDSPIXEL] = 0x00400000U;
 d->heap_base[SGX_HEAP_PDSVERTEX] = 0x00400000U;
 d->heap_base[SGX_HEAP_PIXSHADER] = 0x00400000U;
 d->heap_base[SGX_HEAP_VTXSHADER] = 0x00400000U;
 *out = d;
 return 0;
}
