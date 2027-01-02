/* SPDX-License-Identifier: MIT */
/* PD10 (MT6575 SGX531 0x01160000 rev 0x00010100) kernel backend for
 * Mesa Gallium sgx winsys (implements sgxws_kif over pd10-sgx-uapi.h). */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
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

struct pd10_drm_prime_handle {
 uint32_t handle;
 uint32_t flags;
 int32_t fd;
};
struct pd10_drm_gem_close {
 uint32_t handle;
 uint32_t pad;
};
#define PD10_DRM_IOCTL_GEM_CLOSE          _IOW('d', 0x09, struct pd10_drm_gem_close)
#define PD10_DRM_IOCTL_PRIME_HANDLE_TO_FD _IOWR('d', 0x2d, struct pd10_drm_prime_handle)
#define PD10_DRM_IOCTL_PRIME_FD_TO_HANDLE _IOWR('d', 0x2e, struct pd10_drm_prime_handle)
#define PD10_DRM_CLOEXEC O_CLOEXEC
#define PD10_DRM_RDWR    O_RDWR

struct pd10_kif_bo {
 struct sgxws_bo_impl base;
 unsigned refs;
 uint32_t handle;
 uint32_t size;
 uint32_t raw_size;
 uint32_t gpu_va;
 void *cpu;
 void *raw_cpu;
 bool is_suballoc;
 struct pd10_kif_bo *next;
};

static const struct sgxws_kif pd10_kif;

struct pd10_pool {
 uint32_t handle;
 uint32_t raw_size;
 void *raw_cpu;
 uint32_t base_va;
 void *base_cpu;
 uint32_t cap;
 uint32_t used;
};

struct pd10_kif_dev {
 struct sgxws_dev base;
 int fd;
 pthread_mutex_t bo_lock;
 struct pd10_kif_bo *bos;
 struct pd10_pool pds_pix_pool;
 struct pd10_pool pds_vtx_pool;
 struct pd10_pool usse_pool;
 uint32_t ta_scratch_handle;
 uint32_t ta_scratch_size;
 uint32_t ta_scratch_va;
 void *ta_scratch_cpu;
};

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

static void pd10_gem_close(struct pd10_kif_dev *kd, uint32_t handle) {
 if (!handle) return;
 struct pd10_drm_gem_close req = { .handle = handle };
 int rc = pd10_xioctl(kd->fd, PD10_DRM_IOCTL_GEM_CLOSE, &req);
 if (rc) fprintf(stderr, "[sgx_pd10] gem_close handle=%u rc=%d\n", handle, rc);
}

static void pd10_unmap_close(struct pd10_kif_dev *kd, uint32_t handle,
                             void *cpu, uint32_t size) {
 if (cpu) munmap(cpu, size);
 pd10_gem_close(kd, handle);
}

static void pd10_dev_destroy(struct sgxws_dev *d) {
 struct pd10_kif_dev *kd = pd10_dev(d);
 struct drm_pd10_sgx_param before = {0}, after = {0};
 int rc = pd10_xioctl(kd->fd, DRM_IOCTL_PD10_SGX_GET_PARAM, &before);
 struct pd10_kif_bo *kb = kd->bos;
 while (kb) {
  struct pd10_kif_bo *next = kb->next;
  if (!kb->is_suballoc) pd10_unmap_close(kd, kb->handle, kb->raw_cpu, kb->raw_size);
  free(kb);
  kb = next;
 }
 struct pd10_pool *pools[] = {&kd->pds_pix_pool, &kd->pds_vtx_pool, &kd->usse_pool};
 for (unsigned i = 0; i < sizeof pools / sizeof pools[0]; i++) {
  const struct pd10_pool *pool = pools[i];
  pd10_unmap_close(kd, pool->handle, pool->raw_cpu, pool->raw_size);
 }
 pd10_unmap_close(kd, kd->ta_scratch_handle, kd->ta_scratch_cpu, kd->ta_scratch_size);
 if (!rc && !pd10_xioctl(kd->fd, DRM_IOCTL_PD10_SGX_GET_PARAM, &after))
  fprintf(stderr, "[sgx_pd10] device teardown mm_pages=%u->%u\n",
          before.mm_alloc_pages, after.mm_alloc_pages);
 pthread_mutex_destroy(&kd->bo_lock);
 free(kd);
}

static int pd10_map_bo(struct pd10_kif_dev *kd, uint32_t handle,
                       uint32_t size, void **cpu) {
 struct drm_pd10_sgx_bo_mmap req = { .version = PD10_SGX_ABI, .handle = handle };
 int rc = pd10_xioctl(kd->fd, DRM_IOCTL_PD10_SGX_BO_MMAP, &req);
 if (rc) return rc;
 void *map = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, kd->fd, (off_t)req.offset);
 if (map == MAP_FAILED) return -errno;
 *cpu = map;
 return 0;
}

static int pd10_create_bo(struct pd10_kif_dev *kd, struct drm_pd10_sgx_bo_create *req,
                          uint32_t size, void **cpu) {
 *req = (struct drm_pd10_sgx_bo_create){ .size = size };
 int rc = pd10_xioctl(kd->fd, DRM_IOCTL_PD10_SGX_BO_CREATE, req);
 if (rc) return rc;
 rc = pd10_map_bo(kd, req->handle, req->actual_size, cpu);
 if (rc) pd10_gem_close(kd, req->handle);
 return rc;
}

static int pd10_pool_alloc(struct pd10_kif_dev *kd, struct pd10_pool *pool,
                           uint32_t raw_size, uint32_t window,
                           uint32_t size, uint32_t align,
                           uint32_t *out_va, void **out_cpu) {
 if (!pool->handle) {
  struct drm_pd10_sgx_bo_create req;
  void *cpu;
  int rc = pd10_create_bo(kd, &req, raw_size, &cpu);
  if (rc) return rc;
  uint32_t aligned_va = (req.gpu_va + window - 1U) & ~(window - 1U);
  uint32_t shift = aligned_va - req.gpu_va;
  pool->handle = req.handle;
  pool->raw_size = req.actual_size;
  pool->raw_cpu = cpu;
  pool->base_va = aligned_va;
  pool->base_cpu = (uint8_t *)cpu + shift;
  pool->cap = req.actual_size > shift ? req.actual_size - shift : 0;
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

/* Gallium moves and copies BO descriptors. The implementation is stable. */
static struct pd10_kif_bo *pd10_get_bo(const struct sgxws_bo *bo) {
 if (!bo || !bo->impl || bo->impl->kif != &pd10_kif) return NULL;
 return (struct pd10_kif_bo *)bo->impl;
}

static void pd10_link_bo(struct pd10_kif_dev *kd, struct pd10_kif_bo *kb) {
 kb->refs = 1;
 kb->base.kif = &pd10_kif;
 kb->base.size = kb->size;
 kb->next = kd->bos;
 kd->bos = kb;
}

static void pd10_set_bo(struct sgxws_bo *bo, struct pd10_kif_bo *kb) {
 bo->va = kb->gpu_va;
 bo->map = kb->cpu;
 bo->impl = &kb->base;
}

static int pd10_bo_alloc(struct sgxws_dev *d, struct sgxws_bo *bo,
                         enum sgx_heap heap, uint32_t attribs, uint32_t size,
                         uint32_t align) {
 (void)attribs;
 struct pd10_kif_dev *kd = pd10_dev(d);
 struct pd10_kif_bo *kb = calloc(1, sizeof(*kb));
 if (!kb) return -ENOMEM;
 kb->size = size ? size : 4096U;
 bool is_pds = heap == SGX_HEAP_PDSPIXEL || heap == SGX_HEAP_PDSVERTEX;
 bool is_code = heap == SGX_HEAP_PIXSHADER || heap == SGX_HEAP_VTXSHADER;
 if (is_pds || is_code) {
  struct pd10_pool *pool = (heap == SGX_HEAP_PDSPIXEL) ? &kd->pds_pix_pool :
                           (heap == SGX_HEAP_PDSVERTEX) ? &kd->pds_vtx_pool : &kd->usse_pool;
  pthread_mutex_lock(&kd->bo_lock);
  int rc = pd10_pool_alloc(kd, pool, is_pds ? 0x400000U : 0x100000U,
                           is_pds ? 0x200000U : 0x80000U,
                           kb->size, align, &kb->gpu_va, &kb->cpu);
  if (rc) {
   pthread_mutex_unlock(&kd->bo_lock);
   fprintf(stderr, "[sgx_pd10] pool_alloc heap=%d size=%u rc=%d\n", (int)heap, size, rc);
   free(kb);
   return rc;
  }
  kb->handle = pool->handle;
  kb->is_suballoc = true;
  if (is_pds) {
   d->heap_base[heap] = pool->base_va;
  } else {
   d->heap_base[SGX_HEAP_PIXSHADER] = pool->base_va;
   d->heap_base[SGX_HEAP_VTXSHADER] = pool->base_va;
  }
 } else {
  uint32_t pad_align = (align > 4096U && (align & (align - 1U)) == 0U &&
                        align <= 0x100000U) ? align : 0U;
  if (kb->size > UINT32_MAX - pad_align) {
   free(kb);
   return -EOVERFLOW;
  }
  struct drm_pd10_sgx_bo_create req;
  uint32_t bytes = kb->size + pad_align;
  int rc = pd10_create_bo(kd, &req, bytes, &kb->raw_cpu);
  if (rc) {
   fprintf(stderr, "[sgx_pd10] bo_alloc heap=%d size=%u rc=%d\n", (int)heap, bytes, rc);
   free(kb);
   return rc;
  }
  kb->handle = req.handle;
  kb->raw_size = req.actual_size;
  kb->gpu_va = pad_align ? (req.gpu_va + pad_align - 1U) & ~(pad_align - 1U) : req.gpu_va;
  uint32_t shift = kb->gpu_va - req.gpu_va;
  kb->size = req.actual_size - shift;
  kb->cpu = (uint8_t *)kb->raw_cpu + shift;
  pthread_mutex_lock(&kd->bo_lock);
 }
 pd10_link_bo(kd, kb);
 pthread_mutex_unlock(&kd->bo_lock);
 pd10_set_bo(bo, kb);
 return 0;
}

static void pd10_bo_free(struct sgxws_dev *d, struct sgxws_bo *bo) {
 struct pd10_kif_bo *kb = pd10_get_bo(bo);
 if (!kb) return;
 struct pd10_kif_dev *kd = pd10_dev(d);
 pthread_mutex_lock(&kd->bo_lock);
 struct pd10_kif_bo **pp = &kd->bos;
 while (*pp && *pp != kb) pp = &(*pp)->next;
 if (*pp && --kb->refs == 0) {
  *pp = kb->next;
  if (!kb->is_suballoc) pd10_unmap_close(kd, kb->handle, kb->raw_cpu, kb->raw_size);
  free(kb);
 }
 pthread_mutex_unlock(&kd->bo_lock);
 bo->map = NULL;
 bo->impl = NULL;
}

static int pd10_bo_import(struct sgxws_dev *d, struct sgxws_bo *bo,
                          int fd, uint32_t size) {
 if (!d || !bo || fd < 0) return -EINVAL;
 struct pd10_kif_dev *kd = pd10_dev(d);
 struct pd10_drm_prime_handle ph = { .fd = fd };
 pthread_mutex_lock(&kd->bo_lock);
 int rc = pd10_xioctl(kd->fd, PD10_DRM_IOCTL_PRIME_FD_TO_HANDLE, &ph);
 if (rc) goto out_unlock;

 /* Importing the same dma-buf again returns the same GEM handle. */
 for (struct pd10_kif_bo *kb = kd->bos; kb; kb = kb->next) {
  if (kb->handle != ph.handle) continue;
  if (kb->is_suballoc || size > kb->size) {
   rc = -EINVAL;
  } else {
   kb->refs++;
   pd10_set_bo(bo, kb);
  }
  goto out_unlock;
 }

 struct drm_pd10_sgx_bo_info info = { .version = PD10_SGX_ABI, .handle = ph.handle };
 rc = pd10_xioctl(kd->fd, DRM_IOCTL_PD10_SGX_BO_INFO, &info);
 if (rc) goto out_close;
 if (!info.gpu_va || !info.size || size > info.size) {
  rc = -EINVAL;
  goto out_close;
 }
 struct pd10_kif_bo *kb = calloc(1, sizeof(*kb));
 if (!kb) {
  rc = -ENOMEM;
  goto out_close;
 }
 rc = pd10_map_bo(kd, ph.handle, info.size, &kb->raw_cpu);
 if (rc) {
  free(kb);
  goto out_close;
 }
 kb->handle = ph.handle;
 kb->size = kb->raw_size = info.size;
 kb->gpu_va = info.gpu_va;
 kb->cpu = kb->raw_cpu;
 pd10_link_bo(kd, kb);
 pd10_set_bo(bo, kb);
 goto out_unlock;

out_close:
 pd10_gem_close(kd, ph.handle);
out_unlock:
 pthread_mutex_unlock(&kd->bo_lock);
 return rc;
}

static int pd10_bo_export(struct sgxws_dev *d, const struct sgxws_bo *bo,
                          int *fd) {
 if (!d || !bo || !fd) return -EINVAL;
 struct pd10_kif_dev *kd = pd10_dev(d);
 struct pd10_kif_bo *kb = pd10_get_bo(bo);
 if (!kb || !kb->handle || kb->is_suballoc) {
  fprintf(stderr, "[sgx_pd10] bo_export fail kb=%p h=%u sub=%d va=0x%llx\n",
          (void *)kb, kb ? (unsigned)kb->handle : 0U, kb ? (int)kb->is_suballoc : -1,
          (unsigned long long)bo->va);
  return -ENOENT;
 }
 struct pd10_drm_prime_handle ph;
 memset(&ph, 0, sizeof(ph));
 ph.handle = kb->handle;
 ph.flags = PD10_DRM_CLOEXEC | PD10_DRM_RDWR;
 int rc = pd10_xioctl(kd->fd, PD10_DRM_IOCTL_PRIME_HANDLE_TO_FD, &ph);
 if (rc) {
  fprintf(stderr, "[sgx_pd10] bo_export ioctl h=%u rc=%d\n", (unsigned)kb->handle, rc);
  return rc;
 }
 *fd = ph.fd;
 return 0;
}

static int pd10_bo_kms_handle(const struct sgxws_bo *bo, uint32_t *handle) {
 if (!bo || !handle) return -EINVAL;
 struct pd10_kif_bo *kb = pd10_get_bo(bo);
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
 fflush(stderr);
 return 0;
}

static void pd10_rt_fini(struct sgxws_ctx *ctx, struct sgxws_rt *rt) {
 (void)ctx; (void)rt;
}

static void pd10_ui_submit_result(int rc) {
 const char *frame = getenv("PD10_UI_FRAME_RESULT");
 if (frame && (!strcmp(frame, "pending") || (rc && !strcmp(frame, "0")))) {
  char result[16];
  (void)snprintf(result, sizeof result, "%d", rc < 0 ? -rc : rc);
  (void)setenv("PD10_UI_FRAME_RESULT", result, 1);
 }
}

static void pd10_log_ui_submit(const char *state, const struct sgxws_pd10_ht_sample *sample) {
 const struct sgxws_pd10_ht_metrics *m = &sample->metrics;

 fprintf(stderr, "[sgx-ht-timeout] %s seq=%u slot=%u size=%ux%u target=0x%x"
         " triangles=%u tiles=%u entries=%u peak=%u tile=%u,%u programs=%u textures=%u sa_words=%u"
         " pb=0x%x pb_bytes=%u/%u rgn=0x%x pds=0x%x pds_bo=0x%x pds_bytes=%u/%u"
         " pds_programs=%u pds_max_rows=%u pds_max_code_words=%u"
         " use=0x%x pixev=0x%x rows=%u irq=%u bif=%08x/%08x\n",
         state, sample->seq, sample->slot, sample->width, sample->height, sample->target_va,
         m->triangles, m->tiles, m->tile_entries, m->max_tile_entries, m->tile_x, m->tile_y,
         m->programs, m->textures, m->sa_words, sample->pb_va, m->pb_used, sample->pb_size,
         sample->rgn_va, sample->pds_base, sample->pds_bo, sample->pds_used, sample->pds_limit,
         m->pds_programs, m->max_pds_rows, m->max_pds_code_words,
         sample->use_base, sample->pixev, sample->pixev_rows, sample->irq,
         sample->bif_stat, sample->bif_fault);
}

static void pd10_trace_ui_submit(struct sgxws_ctx *c, uint32_t seq,
                                 const struct drm_pd10_sgx_submit_job *req, int rc) {
 if (c->pd10_ui_timeout_logged || !getenv("PD10_UI_FRAME_RESULT"))
  return;
 if (rc != -ETIMEDOUT && (rc || !req->r3d_irq_hits))
  return;

 const struct sgxws_ht_job *j = &c->ht_job;
 const struct sgxws_pd10_ht_sample sample = {
  .metrics = j->pd10_metrics,
  .seq = seq, .slot = c->slot, .width = req->width, .height = req->height,
  .pb_va = req->request_base, .pb_size = j->pb->impl ? j->pb->impl->size : 0U,
  .rgn_va = j->region_headers, .target_va = c->target.va,
  .pds_base = req->pds_va, .pds_bo = c->pds_pix.bo.va, .pds_used = c->pds_pix.used,
  .pds_limit = c->pds_pix.hi ? c->pds_pix.hi : c->pds_pix.size,
  .use_base = req->use0_va, .pixev = req->use10_va, .pixev_rows = j->pixel_event_rows,
  .irq = req->r3d_irq_hits, .bif_stat = req->bif_int_stat, .bif_fault = req->bif_fault,
 };

 if (!rc) {
  c->pd10_last_ui_submit = sample;
  return;
 }

 c->pd10_ui_timeout_logged = true;
 if (c->pd10_last_ui_submit.metrics.tiles)
  pd10_log_ui_submit("last-ok", &c->pd10_last_ui_submit);
 else
  fputs("[sgx-ht-timeout] last-ok unavailable\n", stderr);
 pd10_log_ui_submit("timeout", &sample);
 fflush(stderr);
}

static int pd10_kick(struct sgxws_ctx *c, uint32_t seq) {
 if (!c || !c->dev) return -EINVAL;
 struct pd10_kif_dev *kd = pd10_dev(c->dev);
 struct pd10_kif_bo *rt_bo = pd10_get_bo(c->target.bo);
 if (c->dev->core && c->dev->core->host_tiled && c->ht_job.pb) {
  const struct sgxws_ht_job *j = &c->ht_job;
  struct pd10_kif_bo *pb_bo = pd10_get_bo(j->pb);
  uint32_t rgn_off = (j->region_headers >= j->pb->va) ? (j->region_headers - j->pb->va) : 0U;
  uint32_t bg_depth_u32 = 0x3f800000U;
  memcpy(&bg_depth_u32, &j->bg_depth, sizeof(bg_depth_u32));
  struct drm_pd10_sgx_submit_job req;
  memset(&req, 0, sizeof(req));
  req.version = PD10_SGX_ABI;
  req.flags = PD10_JOB_FLAG_3D | PD10_JOB_FLAG_HOST_TILED | PD10_JOB_FLAG_AUTO_RECOVER;
  req.ta_handle = pb_bo ? pb_bo->handle : 0U;
  req.rt_handle = rt_bo ? rt_bo->handle : 0U;
  req.zls_handle = ((j->pixel_event_rows & 0xffU) << 24) | (rgn_off & 0x00ffffffU);
  req.width = c->rt ? c->rt->w : ((j->last_tile_x + 1U) * 16U);
  req.height = c->rt ? c->rt->h : ((j->last_tile_y + 1U) * 16U);
  req.clear_argb = bg_depth_u32;
  req.request_base = j->pb->va;
  req.pds_va = c->dev->heap_base[SGX_HEAP_PDSPIXEL];
  req.use0_va = c->dev->heap_base[SGX_HEAP_PIXSHADER];
  req.use10_va = j->pixel_event;
  req.timeout_ms = 500;
  uint64_t start = pd10_perf_clock();
  int rc = pd10_xioctl(kd->fd, DRM_IOCTL_PD10_SGX_SUBMIT_JOB, &req);
  if (start) {
   uint64_t end = pd10_perf_clock();
   const struct sgxws_pd10_ht_metrics *m = &j->pd10_metrics;
   /* The compositor resets this bounded submit list before each frame. */
   char stats[512];
   const char *prev = getenv("PD10_M12_STATS");
   int n = snprintf(stats, sizeof stats, "%s %llu,%llu,%llu,%u,%u,%u,%u,%u,%d,%u,%x,%x",
                    prev ? prev : "", (unsigned long long)c->pd10_geom_us,
                    (unsigned long long)m->bin_us, (unsigned long long)(end-start), req.elapsed_us,
                    m->triangles, m->tiles, m->tile_entries, m->programs, rc,
                    req.r3d_irq_hits, req.bif_int_stat, req.bif_fault);
   if (n < 0 || (size_t)n >= sizeof stats || setenv("PD10_M12_STATS", stats, 1))
    (void)setenv("PD10_M12_STATS", " overflow", 1);
   if (rc || !req.r3d_irq_hits || req.bif_fault)
    fprintf(stderr, "[m12-error] frame=%s seq=%u rc=%d irq=%u bif=%08x fault=%08x\n",
            getenv("PD10_M12_FRAME"), seq, rc, req.r3d_irq_hits, req.bif_int_stat, req.bif_fault);
  }
  c->pd10_geom_us = 0;
  pd10_ui_submit_result(rc);
  pd10_trace_ui_submit(c, seq, &req, rc);
  const char *uniform_probe = getenv("PD10_UNIFORM_PROBE");
  if (j->pd10_sa9_probe || uniform_probe || seq <= 3U || rc != 0) {
   fprintf(stderr, "[sgx_pd10] ht_kick seq=%u pb=%u rt=%u %ux%u pb_va=0x%x rgn=0x%x pds=0x%x u0=0x%x pixev=0x%x rows=%u rc=%d irq=%u bif=%08x/%08x\n",
           seq, req.ta_handle, req.rt_handle, req.width, req.height,
           req.request_base, j->region_headers, req.pds_va, req.use0_va,
           j->pixel_event, j->pixel_event_rows, rc, req.r3d_irq_hits,
           req.bif_int_stat, req.bif_fault);
   fflush(stderr);
  }
  if (j->pd10_sa9_probe || uniform_probe) {
   char result[96];
   snprintf(result, sizeof result, "%d %u %08x %08x %u",
            rc, req.r3d_irq_hits, req.bif_int_stat, req.bif_fault,
            (unsigned)j->pd10_primary_const);
   (void)setenv(j->pd10_sa9_probe ? "PD10_SA9_RESULT" : "PD10_UNIFORM_RESULT", result, 1);
  }
  return rc;
 }
 struct pd10_kif_bo *ta_bo = pd10_get_bo(&c->vdm.bo);
 uint32_t ta_handle = ta_bo ? ta_bo->handle : 0;
 int empty_vdm = 0;
 if (ta_bo && ta_bo->size < 0x320000U) {
  if (!kd->ta_scratch_handle) {
   struct drm_pd10_sgx_bo_create breq;
   void *cpu;
   if (!pd10_create_bo(kd, &breq, 0x320000U, &cpu)) {
    kd->ta_scratch_handle = breq.handle;
    kd->ta_scratch_size = breq.actual_size;
    kd->ta_scratch_va = breq.gpu_va;
    kd->ta_scratch_cpu = cpu;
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
    fprintf(stderr, "[sgx_pd10] vdm_scan size=%u first_nz_off=0x%x val=0x%08x map_eq=%d\n",
            ta_bo->size, nz_off, nz_val, ta_bo->cpu == c->vdm.bo.map);
    if (seq <= 2U) {
     pthread_mutex_lock(&kd->bo_lock);
     for (struct pd10_kif_bo *kb = kd->bos; kb; kb = kb->next) {
      if (!kb->cpu || kb->size < 16U) continue;
      const uint32_t *kw = (const uint32_t *)kb->cpu;
      uint32_t kw_n = kb->size / 4U, f_off = 0xffffffffU, f_v0 = 0U, f_v1 = 0U;
      for (uint32_t j = 0; j < kw_n; j++) {
       if (kw[j]) { f_off = j * 4U; f_v0 = kw[j]; f_v1 = (j + 1U < kw_n) ? kw[j + 1U] : 0U; break; }
      }
      if (f_off != 0xffffffffU)
       fprintf(stderr, "[sgx_pd10] bo_nz h=%u sub=%d va=0x%x sz=%u off=0x%x w=%08x/%08x\n",
               kb->handle, kb->is_suballoc, kb->gpu_va, kb->size, f_off, f_v0, f_v1);
     }
     pthread_mutex_unlock(&kd->bo_lock);
    }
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
 if (seq <= 3U)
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
 rc = pthread_mutex_init(&kd->bo_lock, NULL);
 if (rc) {
  free(kd);
  return -rc;
 }
 kd->fd = fd;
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
 kd->base.usse_base_index[0] = 0;
 kd->base.usse_base_index[1] = 10;
 kd->base.usse_window_log2 = 15; /* 32 KiB windows on SGX530/531 */
 kd->base.doutu_offset_bytes = true;
 *out = &kd->base;
 return 0;
}

int sgxws_powervr_sgx_dev_create(int fd, const struct sgxws_dev_options *opts,
                                 struct sgxws_dev **out) {
 return sgxws_open_powervr_sgx(fd, (const struct sgxws_opts *)opts, out);
}
