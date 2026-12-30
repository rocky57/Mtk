/* SPDX-License-Identifier: MIT */
/* PD10 / MT6575 SGX531 DRM winsys adapter for Mesa Gallium 'sgx' backend.
 * Bridges Mesa buffer allocation, zero-copy GEM mmap, context creation,
 * unified TA->3D job submission, fence waits, and GPU fault recovery to
 * /dev/dri/renderD128 (pd10-sgx-uapi.h). */
#ifndef PD10_SGX_WINSYS_H
#define PD10_SGX_WINSYS_H

#include <stddef.h>
#include <stdint.h>
#include "../module/pd10-sgx-uapi.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef int (*pd10_ws_ioctl_fn)(int fd, unsigned long req, void *arg);

struct pd10_ws {
	int fd;
	int own_fd;
	uint32_t core_id;
	uint32_t core_rev;
	uint32_t caps_flags;
	uint32_t bif_va_bits;
	pd10_ws_ioctl_fn ioctl_fn;
};

struct pd10_ws_bo {
	struct pd10_ws *ws;
	uint32_t handle;
	uint32_t gpu_va;
	uint32_t dma_addr;
	uint32_t size;
	uint64_t mmap_offset;
	void *cpu_map;
	int map_is_mmap;
};

struct pd10_ws_job {
	uint32_t ctx_id;
	uint32_t flags;
	uint32_t ta_handle;
	uint32_t rt_handle;
	uint32_t zls_handle;
	uint32_t width;
	uint32_t height;
	uint32_t clear_argb;
	uint32_t request_base;
	uint32_t pds_va;
	uint32_t use0_va;
	uint32_t use10_va;
	uint32_t timeout_ms;
	/* outputs */
	uint32_t fence;
	uint32_t ta_irq_hits;
	uint32_t r3d_irq_hits;
	uint32_t bif_int_stat;
	uint32_t bif_fault;
	uint32_t elapsed_us;
};

int pd10_ws_init_fd(struct pd10_ws *ws, int fd, int own_fd, pd10_ws_ioctl_fn ioctl_fn);
int pd10_ws_open(struct pd10_ws *ws, const char *render_node);
void pd10_ws_close(struct pd10_ws *ws);

int pd10_ws_bo_create(struct pd10_ws *ws, uint32_t size, struct pd10_ws_bo *bo);
int pd10_ws_bo_info(struct pd10_ws *ws, uint32_t handle, struct drm_pd10_sgx_bo_info *out);
int pd10_ws_bo_export_dmabuf(struct pd10_ws_bo *bo, int *dmabuf_fd_out);
int pd10_ws_bo_import_dmabuf(struct pd10_ws *ws, int dmabuf_fd, struct pd10_ws_bo *bo_out);
void *pd10_ws_bo_map(struct pd10_ws_bo *bo);
int pd10_ws_bo_flush(struct pd10_ws_bo *bo, uint32_t offset, uint32_t size);
int pd10_ws_bo_invalidate(struct pd10_ws_bo *bo, uint32_t offset, uint32_t size);
void pd10_ws_bo_unmap(struct pd10_ws_bo *bo);
int pd10_ws_bo_wait(struct pd10_ws_bo *bo, uint32_t timeout_ms);
void pd10_ws_bo_destroy(struct pd10_ws_bo *bo);

int pd10_ws_ctx_create(struct pd10_ws *ws, uint32_t *ctx_id_out);
int pd10_ws_ctx_destroy(struct pd10_ws *ws, uint32_t ctx_id);
int pd10_ws_submit_job(struct pd10_ws *ws, struct pd10_ws_job *job);
int pd10_ws_wait_fence(struct pd10_ws *ws, uint32_t ctx_id, uint32_t fence,
		       uint32_t timeout_ms, uint32_t *completed_out);
int pd10_ws_recover(struct pd10_ws *ws, uint32_t *reset_count_out);

#ifdef __cplusplus
}
#endif

#endif
