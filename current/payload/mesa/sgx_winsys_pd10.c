/* SPDX-License-Identifier: MIT */
#include "sgx_winsys_pd10.h"

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#ifndef DRM_IOCTL_GEM_CLOSE
struct pd10_drm_gem_close {
	uint32_t handle;
	uint32_t pad;
};
#define PD10_DRM_IOCTL_GEM_CLOSE _IOW('d', 0x09, struct pd10_drm_gem_close)
#else
#define PD10_DRM_IOCTL_GEM_CLOSE DRM_IOCTL_GEM_CLOSE
#endif

struct pd10_ws_prime_handle {
	uint32_t handle;
	uint32_t flags;
	int32_t fd;
};
#define PD10_WS_IOCTL_PRIME_HANDLE_TO_FD _IOWR('d', 0x2d, struct pd10_ws_prime_handle)
#define PD10_WS_IOCTL_PRIME_FD_TO_HANDLE _IOWR('d', 0x2e, struct pd10_ws_prime_handle)

static int default_ioctl(int fd, unsigned long req, void *arg)
{
	int rc;
	do {
		rc = ioctl(fd, req, arg);
	} while (rc < 0 && errno == EINTR);
	return rc;
}

static int ws_ioctl(struct pd10_ws *ws, unsigned long req, void *arg)
{
	if (!ws || ws->fd < 0) {
		errno = EBADF;
		return -1;
	}
	return (ws->ioctl_fn ? ws->ioctl_fn : default_ioctl)(ws->fd, req, arg);
}

int pd10_ws_init_fd(struct pd10_ws *ws, int fd, int own_fd, pd10_ws_ioctl_fn ioctl_fn)
{
	struct drm_pd10_sgx_param param;
	struct pd10_sgx_caps caps;

	if (!ws || fd < 0) {
		errno = EINVAL;
		return -1;
	}
	memset(ws, 0, sizeof(*ws));
	ws->fd = fd;
	ws->own_fd = own_fd ? 1 : 0;
	ws->ioctl_fn = ioctl_fn;

	memset(&param, 0, sizeof(param));
	if (ws_ioctl(ws, DRM_IOCTL_PD10_SGX_GET_PARAM, &param) != 0)
		return -1;
	ws->core_id = param.core_id;
	ws->core_rev = param.core_rev;
	ws->bif_va_bits = param.bif_va_bits;

	memset(&caps, 0, sizeof(caps));
	caps.version = PD10_SGX_ABI;
	if (ws_ioctl(ws, DRM_IOCTL_PD10_SGX_GET_CAPS, &caps) != 0)
		return -1;
	ws->caps_flags = caps.flags;
	return 0;
}

int pd10_ws_open(struct pd10_ws *ws, const char *render_node)
{
	const char *path = (render_node && *render_node) ? render_node : "/dev/dri/renderD128";
	int fd = open(path, O_RDWR | O_CLOEXEC);
	if (fd < 0)
		return -1;
	if (pd10_ws_init_fd(ws, fd, 1, NULL) != 0) {
		int saved = errno;
		close(fd);
		ws->fd = -1;
		errno = saved;
		return -1;
	}
	return 0;
}

void pd10_ws_close(struct pd10_ws *ws)
{
	if (!ws)
		return;
	if (ws->own_fd && ws->fd >= 0)
		close(ws->fd);
	ws->fd = -1;
	ws->own_fd = 0;
}

int pd10_ws_bo_create(struct pd10_ws *ws, uint32_t size, struct pd10_ws_bo *bo)
{
	struct drm_pd10_sgx_bo_create req;

	if (!ws || !bo || size == 0U) {
		errno = EINVAL;
		return -1;
	}
	memset(bo, 0, sizeof(*bo));
	memset(&req, 0, sizeof(req));
	req.size = size;
	if (ws_ioctl(ws, DRM_IOCTL_PD10_SGX_BO_CREATE, &req) != 0)
		return -1;
	bo->ws = ws;
	bo->handle = req.handle;
	bo->gpu_va = req.gpu_va;
	bo->dma_addr = req.dma_addr;
	bo->size = req.actual_size ? req.actual_size : size;
	return 0;
}

int pd10_ws_bo_info(struct pd10_ws *ws, uint32_t handle, struct drm_pd10_sgx_bo_info *out)
{
	if (!ws || !handle || !out) {
		errno = EINVAL;
		return -1;
	}
	memset(out, 0, sizeof(*out));
	out->version = PD10_SGX_ABI;
	out->handle = handle;
	return ws_ioctl(ws, DRM_IOCTL_PD10_SGX_BO_INFO, out);
}

int pd10_ws_bo_export_dmabuf(struct pd10_ws_bo *bo, int *dmabuf_fd_out)
{
	struct pd10_ws_prime_handle ph;

	if (!bo || !bo->ws || !bo->handle || !dmabuf_fd_out) {
		errno = EINVAL;
		return -1;
	}
	memset(&ph, 0, sizeof(ph));
	ph.handle = bo->handle;
	ph.flags = O_CLOEXEC | O_RDWR;
	if (ws_ioctl(bo->ws, PD10_WS_IOCTL_PRIME_HANDLE_TO_FD, &ph) != 0)
		return -1;
	*dmabuf_fd_out = ph.fd;
	return 0;
}

int pd10_ws_bo_import_dmabuf(struct pd10_ws *ws, int dmabuf_fd, struct pd10_ws_bo *bo_out)
{
	struct pd10_ws_prime_handle ph;
	struct drm_pd10_sgx_bo_info info;

	if (!ws || dmabuf_fd < 0 || !bo_out) {
		errno = EINVAL;
		return -1;
	}
	memset(bo_out, 0, sizeof(*bo_out));
	memset(&ph, 0, sizeof(ph));
	ph.fd = dmabuf_fd;
	if (ws_ioctl(ws, PD10_WS_IOCTL_PRIME_FD_TO_HANDLE, &ph) != 0)
		return -1;
	if (pd10_ws_bo_info(ws, ph.handle, &info) != 0) {
		int saved = errno;
		struct { uint32_t handle, pad; } cls = { ph.handle, 0U };
		(void)ws_ioctl(ws, PD10_DRM_IOCTL_GEM_CLOSE, &cls);
		errno = saved;
		return -1;
	}
	bo_out->ws = ws;
	bo_out->handle = ph.handle;
	bo_out->gpu_va = info.gpu_va;
	bo_out->dma_addr = info.dma_addr;
	bo_out->size = info.size;
	return 0;
}

void *pd10_ws_bo_map(struct pd10_ws_bo *bo)
{
	struct drm_pd10_sgx_bo_mmap mreq;

	if (!bo || !bo->ws || !bo->handle || !bo->size) {
		errno = EINVAL;
		return NULL;
	}
	if (bo->cpu_map)
		return bo->cpu_map;

	/* Fast zero-copy path via DRM_IOCTL_PD10_SGX_BO_MMAP + mmap() when available. */
	if (bo->ws->caps_flags & PD10_CAP_MESA_WINSYS) {
		memset(&mreq, 0, sizeof(mreq));
		mreq.version = PD10_SGX_ABI;
		mreq.handle = bo->handle;
		if (ws_ioctl(bo->ws, DRM_IOCTL_PD10_SGX_BO_MMAP, &mreq) == 0 && !bo->ws->ioctl_fn) {
			void *p = mmap(NULL, bo->size, PROT_READ | PROT_WRITE,
				       MAP_SHARED, bo->ws->fd, (off_t)mreq.offset);
			if (p != MAP_FAILED) {
				bo->mmap_offset = mreq.offset;
				bo->cpu_map = p;
				bo->map_is_mmap = 1;
				return p;
			}
		}
	}

	/* Portable shadow buffer fallback backed by BO_READ / BO_WRITE ioctls. */
	void *shadow = calloc(1, bo->size);
	if (!shadow)
		return NULL;
	struct drm_pd10_sgx_bo_read rreq;
	memset(&rreq, 0, sizeof(rreq));
	rreq.handle = bo->handle;
	rreq.offset = 0U;
	rreq.size = bo->size;
	rreq.user_ptr = (uint64_t)(uintptr_t)shadow;
	if (ws_ioctl(bo->ws, DRM_IOCTL_PD10_SGX_BO_READ, &rreq) != 0) {
		free(shadow);
		return NULL;
	}
	bo->cpu_map = shadow;
	bo->map_is_mmap = 0;
	return shadow;
}

int pd10_ws_bo_flush(struct pd10_ws_bo *bo, uint32_t offset, uint32_t size)
{
	if (!bo || !bo->ws || !bo->cpu_map || offset > bo->size || size > bo->size - offset) {
		errno = EINVAL;
		return -1;
	}
	if (bo->map_is_mmap || size == 0U)
		return 0;
	struct pd10_sgx_upload ureq;
	memset(&ureq, 0, sizeof(ureq));
	ureq.version = PD10_SGX_ABI;
	ureq.handle = bo->handle;
	ureq.offset = offset;
	ureq.size = size;
	ureq.user_ptr = (uint64_t)(uintptr_t)((unsigned char *)bo->cpu_map + offset);
	return ws_ioctl(bo->ws, DRM_IOCTL_PD10_SGX_BO_WRITE, &ureq);
}

int pd10_ws_bo_invalidate(struct pd10_ws_bo *bo, uint32_t offset, uint32_t size)
{
	if (!bo || !bo->ws || !bo->cpu_map || offset > bo->size || size > bo->size - offset) {
		errno = EINVAL;
		return -1;
	}
	if (bo->map_is_mmap || size == 0U)
		return 0;
	struct drm_pd10_sgx_bo_read rreq;
	memset(&rreq, 0, sizeof(rreq));
	rreq.handle = bo->handle;
	rreq.offset = offset;
	rreq.size = size;
	rreq.user_ptr = (uint64_t)(uintptr_t)((unsigned char *)bo->cpu_map + offset);
	return ws_ioctl(bo->ws, DRM_IOCTL_PD10_SGX_BO_READ, &rreq);
}

void pd10_ws_bo_unmap(struct pd10_ws_bo *bo)
{
	if (!bo || !bo->cpu_map)
		return;
	if (bo->map_is_mmap)
		munmap(bo->cpu_map, bo->size);
	else
		free(bo->cpu_map);
	bo->cpu_map = NULL;
	bo->map_is_mmap = 0;
}

int pd10_ws_bo_wait(struct pd10_ws_bo *bo, uint32_t timeout_ms)
{
	struct drm_pd10_sgx_bo_wait req;

	if (!bo || !bo->ws || !bo->handle) {
		errno = EINVAL;
		return -1;
	}
	memset(&req, 0, sizeof(req));
	req.version = PD10_SGX_ABI;
	req.handle = bo->handle;
	req.timeout_ms = timeout_ms;
	return ws_ioctl(bo->ws, DRM_IOCTL_PD10_SGX_BO_WAIT, &req);
}

void pd10_ws_bo_destroy(struct pd10_ws_bo *bo)
{
	if (!bo)
		return;
	pd10_ws_bo_unmap(bo);
	if (bo->ws && bo->handle) {
		struct { uint32_t handle, pad; } cls = { bo->handle, 0U };
		(void)ws_ioctl(bo->ws, PD10_DRM_IOCTL_GEM_CLOSE, &cls);
	}
	bo->handle = 0U;
	bo->gpu_va = 0U;
	bo->size = 0U;
}

int pd10_ws_ctx_create(struct pd10_ws *ws, uint32_t *ctx_id_out)
{
	struct drm_pd10_sgx_ctx req;

	if (!ws || !ctx_id_out) {
		errno = EINVAL;
		return -1;
	}
	memset(&req, 0, sizeof(req));
	req.version = PD10_SGX_ABI;
	if (ws_ioctl(ws, DRM_IOCTL_PD10_SGX_CTX_CREATE, &req) != 0)
		return -1;
	*ctx_id_out = req.ctx_id;
	return 0;
}

int pd10_ws_ctx_destroy(struct pd10_ws *ws, uint32_t ctx_id)
{
	struct drm_pd10_sgx_ctx req;

	if (!ws || !ctx_id) {
		errno = EINVAL;
		return -1;
	}
	memset(&req, 0, sizeof(req));
	req.version = PD10_SGX_ABI;
	req.ctx_id = ctx_id;
	return ws_ioctl(ws, DRM_IOCTL_PD10_SGX_CTX_DESTROY, &req);
}

int pd10_ws_submit_job(struct pd10_ws *ws, struct pd10_ws_job *job)
{
	struct drm_pd10_sgx_submit_job req;

	if (!ws || !job) {
		errno = EINVAL;
		return -1;
	}
	memset(&req, 0, sizeof(req));
	req.version = PD10_SGX_ABI;
	req.ctx_id = job->ctx_id;
	req.flags = job->flags;
	req.ta_handle = job->ta_handle;
	req.rt_handle = job->rt_handle;
	req.zls_handle = job->zls_handle;
	req.width = job->width;
	req.height = job->height;
	req.clear_argb = job->clear_argb;
	req.request_base = job->request_base;
	req.pds_va = job->pds_va;
	req.use0_va = job->use0_va;
	req.use10_va = job->use10_va;
	req.timeout_ms = job->timeout_ms;

	int rc = ws_ioctl(ws, DRM_IOCTL_PD10_SGX_SUBMIT_JOB, &req);
	job->fence = req.fence;
	job->ta_irq_hits = req.ta_irq_hits;
	job->r3d_irq_hits = req.r3d_irq_hits;
	job->bif_int_stat = req.bif_int_stat;
	job->bif_fault = req.bif_fault;
	job->elapsed_us = req.elapsed_us;
	return rc;
}

int pd10_ws_wait_fence(struct pd10_ws *ws, uint32_t ctx_id, uint32_t fence,
		       uint32_t timeout_ms, uint32_t *completed_out)
{
	struct drm_pd10_sgx_wait_fence req;

	if (!ws || !ctx_id) {
		errno = EINVAL;
		return -1;
	}
	memset(&req, 0, sizeof(req));
	req.version = PD10_SGX_ABI;
	req.ctx_id = ctx_id;
	req.fence = fence;
	req.timeout_ms = timeout_ms;
	int rc = ws_ioctl(ws, DRM_IOCTL_PD10_SGX_WAIT_FENCE, &req);
	if (completed_out)
		*completed_out = req.completed_fence;
	return rc;
}

int pd10_ws_recover(struct pd10_ws *ws, uint32_t *reset_count_out)
{
	struct drm_pd10_sgx_recover req;

	if (!ws) {
		errno = EINVAL;
		return -1;
	}
	memset(&req, 0, sizeof(req));
	req.version = PD10_SGX_ABI;
	int rc = ws_ioctl(ws, DRM_IOCTL_PD10_SGX_RECOVER, &req);
	if (rc == 0 && reset_count_out)
		*reset_count_out = req.reset_count;
	return rc;
}
