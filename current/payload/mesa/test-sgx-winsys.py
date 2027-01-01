#!/usr/bin/env python3
"""Host regression tests for Stage 3 SGX531 DRM winsys uAPI and IRQ wait_queue policy."""
from __future__ import annotations

import os
from pathlib import Path
import shlex
import subprocess
import tempfile

P = Path(__file__).resolve().parent
PAYLOAD = P.parent

HARNESS = r'''
#include "sgx_winsys_pd10.h"
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

static unsigned char g_bo_mem[4][16384];
static uint32_t g_next_handle = 1;
static uint32_t g_ctx_fence = 0;
static uint32_t g_reset_count = 0;
static int g_inject_fault = 0;

static int mock_ioctl(int fd, unsigned long req, void *arg) {
	(void)fd;
	if (req == DRM_IOCTL_PD10_SGX_GET_PARAM) {
		struct drm_pd10_sgx_param *p = arg;
		p->core_id = 0x01160000U;
		p->core_rev = 0x00010100U;
		p->bif_va_bits = 28U;
		return 0;
	}
	if (req == DRM_IOCTL_PD10_SGX_GET_CAPS) {
		struct pd10_sgx_caps *c = arg;
		assert(c->version == PD10_SGX_ABI);
		c->flags = PD10_SGX_CAP_TRI64 | PD10_CAP_CTX_QUEUE |
			   PD10_CAP_RECOVERY | PD10_CAP_MESA_WINSYS |
			   PD10_CAP_PRIME_SCANOUT;
		return 0;
	}
	if (req == DRM_IOCTL_PD10_SGX_BO_CREATE) {
		struct drm_pd10_sgx_bo_create *b = arg;
		if (g_next_handle > 4 || b->size > sizeof(g_bo_mem[0])) {
			errno = ENOMEM;
			return -1;
		}
		b->handle = g_next_handle++;
		b->actual_size = (b->size + 4095U) & ~4095U;
		b->gpu_va = 0x00400000U + (b->handle - 1U) * 0x00100000U;
		b->dma_addr = 0x02000000U + b->handle * 0x10000U;
		return 0;
	}
	if (req == DRM_IOCTL_PD10_SGX_BO_MMAP) {
		struct drm_pd10_sgx_bo_mmap *m = arg;
		assert(m->version == PD10_SGX_ABI && m->handle >= 1 && m->handle <= 4);
		m->offset = (uint64_t)m->handle << 20;
		return 0;
	}
	if (req == DRM_IOCTL_PD10_SGX_BO_READ) {
		struct drm_pd10_sgx_bo_read *r = arg;
		assert(r->handle >= 1 && r->handle <= 4);
		memcpy((void *)(uintptr_t)r->user_ptr, g_bo_mem[r->handle - 1] + r->offset, r->size);
		return 0;
	}
	if (req == DRM_IOCTL_PD10_SGX_BO_WRITE) {
		struct pd10_sgx_upload *u = arg;
		assert(u->version == PD10_SGX_ABI && u->handle >= 1 && u->handle <= 4);
		memcpy(g_bo_mem[u->handle - 1] + u->offset, (const void *)(uintptr_t)u->user_ptr, u->size);
		return 0;
	}
	if (req == DRM_IOCTL_PD10_SGX_BO_WAIT) {
		struct drm_pd10_sgx_bo_wait *w = arg;
		assert(w->version == PD10_SGX_ABI && w->handle >= 1 && w->handle <= 4);
		w->busy = 0U;
		w->reset_count = g_reset_count;
		return 0;
	}
	if (req == DRM_IOCTL_PD10_SGX_BO_INFO) {
		struct drm_pd10_sgx_bo_info *i = arg;
		assert(i->version == PD10_SGX_ABI);
		if (i->handle < 1 || i->handle > 4) { errno = ENOENT; return -1; }
		i->gpu_va = 0x00400000U + (i->handle - 1U) * 0x00100000U;
		i->dma_addr = 0x02000000U + i->handle * 0x10000U;
		i->size = 16384U;
		i->flags = PD10_BO_INFO_CONTIG | PD10_BO_INFO_SCANOUT_OK;
		return 0;
	}
	{
		struct mock_prime_hnd { uint32_t handle; uint32_t flags; int32_t fd; };
		if (req == _IOWR('d', 0x2d, struct mock_prime_hnd)) {
			struct mock_prime_hnd *ph = arg;
			if (ph->handle < 1 || ph->handle > 4) { errno = ENOENT; return -1; }
			ph->fd = (int32_t)(100 + ph->handle);
			return 0;
		}
		if (req == _IOWR('d', 0x2e, struct mock_prime_hnd)) {
			struct mock_prime_hnd *ph = arg;
			if (ph->fd < 101 || ph->fd > 104) { errno = EBADF; return -1; }
			ph->handle = (uint32_t)(ph->fd - 100);
			return 0;
		}
	}
	if (req == DRM_IOCTL_PD10_SGX_CTX_CREATE) {
		struct drm_pd10_sgx_ctx *c = arg;
		assert(c->version == PD10_SGX_ABI);
		c->ctx_id = 1U;
		c->reset_count = g_reset_count;
		return 0;
	}
	if (req == DRM_IOCTL_PD10_SGX_CTX_DESTROY) {
		struct drm_pd10_sgx_ctx *c = arg;
		assert(c->version == PD10_SGX_ABI && c->ctx_id == 1U);
		return 0;
	}
	if (req == DRM_IOCTL_PD10_SGX_SUBMIT_JOB) {
		struct drm_pd10_sgx_submit_job *j = arg;
		assert(j->version == PD10_SGX_ABI);
		if (g_inject_fault) {
			j->bif_int_stat = 0x0000c010U;
			j->bif_fault = 0x01118050U;
			if (j->flags & PD10_JOB_FLAG_AUTO_RECOVER)
				g_reset_count++;
			errno = EIO;
			return -1;
		}
		j->ta_irq_hits = (j->flags & PD10_JOB_FLAG_TA) ? 1U : 0U;
		j->r3d_irq_hits = (j->flags & PD10_JOB_FLAG_3D) ? 1U : 0U;
		j->bif_int_stat = 0x00008000U;
		j->bif_fault = 0U;
		j->elapsed_us = 1420U;
		j->fence = ++g_ctx_fence;
		/* Stamp expected pixel into RT BO */
		if (j->rt_handle >= 1 && j->rt_handle <= 4)
			memcpy(g_bo_mem[j->rt_handle - 1], &j->clear_argb, 4);
		return 0;
	}
	if (req == DRM_IOCTL_PD10_SGX_WAIT_FENCE) {
		struct drm_pd10_sgx_wait_fence *f = arg;
		f->completed_fence = g_ctx_fence;
		f->reset_count = g_reset_count;
		return (f->fence <= g_ctx_fence) ? 0 : (errno = ETIMEDOUT, -1);
	}
	if (req == DRM_IOCTL_PD10_SGX_RECOVER) {
		struct drm_pd10_sgx_recover *r = arg;
		r->reset_count = ++g_reset_count;
		return 0;
	}
	return 0;
}

int main(void) {
	/* ABI size assertions for Stage 3 UAPI structs */
	assert(sizeof(struct drm_pd10_sgx_bo_mmap) == 24U);
	assert(sizeof(struct drm_pd10_sgx_submit_job) == 80U);
	assert(sizeof(struct drm_pd10_sgx_bo_wait) == 24U);
	assert(sizeof(struct drm_pd10_sgx_bo_info) == 24U);

	struct pd10_ws ws;
	assert(pd10_ws_init_fd(&ws, 99, 0, mock_ioctl) == 0);
	assert(ws.core_id == 0x01160000U && (ws.caps_flags & PD10_CAP_MESA_WINSYS));

	uint32_t ctx = 0;
	assert(pd10_ws_ctx_create(&ws, &ctx) == 0 && ctx == 1U);

	struct pd10_ws_bo ta_bo, rt_bo;
	assert(pd10_ws_bo_create(&ws, 4096U, &ta_bo) == 0);
	assert(pd10_ws_bo_create(&ws, 16384U, &rt_bo) == 0);

	unsigned char *ta_ptr = pd10_ws_bo_map(&ta_bo);
	assert(ta_ptr != NULL);
	memcpy(ta_ptr, "VDM_STREAM", 10);
	assert(pd10_ws_bo_flush(&ta_bo, 0, 10) == 0);
	assert(memcmp(g_bo_mem[ta_bo.handle - 1], "VDM_STREAM", 10) == 0);

	struct pd10_ws_job job;
	memset(&job, 0, sizeof(job));
	job.ctx_id = ctx;
	job.flags = PD10_JOB_FLAG_TA | PD10_JOB_FLAG_3D | PD10_JOB_FLAG_AUTO_RECOVER;
	job.ta_handle = ta_bo.handle;
	job.rt_handle = rt_bo.handle;
	job.width = 1024U;
	job.height = 600U;
	job.clear_argb = 0xff112233U;
	job.request_base = ta_bo.gpu_va;
	job.pds_va = ta_bo.gpu_va;
	job.use0_va = ta_bo.gpu_va + 0x19000U;
	job.use10_va = ta_bo.gpu_va + 0x17000U;
	job.timeout_ms = 1200U;
	assert(pd10_ws_submit_job(&ws, &job) == 0);
	assert(job.fence == 1U && job.ta_irq_hits == 1U && job.r3d_irq_hits == 1U);

	uint32_t done = 0;
	assert(pd10_ws_wait_fence(&ws, ctx, job.fence, 100U, &done) == 0 && done == 1U);
	assert(pd10_ws_bo_wait(&rt_bo, 100U) == 0);

	uint32_t *rt_ptr = pd10_ws_bo_map(&rt_bo);
	assert(rt_ptr != NULL && rt_ptr[0] == 0xff112233U);

	/* Zero-copy PRIME DMA-BUF export + import + BO_INFO physical/GPU VA identity */
	int dmabuf_fd = -1;
	assert(pd10_ws_bo_export_dmabuf(&rt_bo, &dmabuf_fd) == 0 && dmabuf_fd == 102);
	struct pd10_ws_bo imp_bo;
	assert(pd10_ws_bo_import_dmabuf(&ws, dmabuf_fd, &imp_bo) == 0);
	assert(imp_bo.handle == rt_bo.handle && imp_bo.gpu_va == rt_bo.gpu_va &&
	       imp_bo.dma_addr == rt_bo.dma_addr && imp_bo.size == 16384U);
	assert(pd10_ws_bo_import_dmabuf(&ws, -1, &imp_bo) != 0);
	struct drm_pd10_sgx_bo_info binfo;
	assert(pd10_ws_bo_info(&ws, rt_bo.handle, &binfo) == 0 &&
	       (binfo.flags & (PD10_BO_INFO_CONTIG | PD10_BO_INFO_SCANOUT_OK)) ==
	       (PD10_BO_INFO_CONTIG | PD10_BO_INFO_SCANOUT_OK));

	/* Fault injection + auto-recovery */
	g_inject_fault = 1;
	assert(pd10_ws_submit_job(&ws, &job) != 0 && job.bif_fault == 0x01118050U);
	assert(g_reset_count == 1U);
	uint32_t rc_after = 0;
	assert(pd10_ws_recover(&ws, &rc_after) == 0 && rc_after == 2U);

	pd10_ws_bo_destroy(&rt_bo);
	pd10_ws_bo_destroy(&ta_bo);
	assert(pd10_ws_ctx_destroy(&ws, ctx) == 0);
	pd10_ws_close(&ws);
	return 0;
}
'''


def main() -> None:
    # Verify kernel driver wires IRQ wait_queue + Stage 3 ioctls + GEM mmap
    drv = (PAYLOAD / 'module' / 'pd10-sgx-probe.c').read_text(encoding='utf-8')
    for want in ('wait_queue_head_t irq_wq;', 'init_waitqueue_head(&s->irq_wq);',
                 'wake_up_all(&s->irq_wq);', 'wait_event_timeout(s->irq_wq,',
                 '.mmap = pd10_sgx_bo_mmap,', 'PD10_CAP_MESA_WINSYS',
                 'DRM_IOCTL_DEF_DRV(PD10_SGX_BO_MMAP,',
                 'DRM_IOCTL_DEF_DRV(PD10_SGX_SUBMIT_JOB,',
                 'DRM_IOCTL_DEF_DRV(PD10_SGX_BO_WAIT,',
                 'DRM_IOCTL_DEF_DRV(PD10_SGX_BO_INFO,',
                 'PD10_CAP_PRIME_SCANOUT',
                 'pd10_sgx_bo_get_sg_table',
                 '.prime_handle_to_fd = drm_gem_prime_handle_to_fd,',
                 '.prime_fd_to_handle = drm_gem_prime_fd_to_handle,'):
        assert want in drv, f'missing {want} in pd10-sgx-probe.c'

    backend = (P / 'sgx_pd10_backend.c').read_text(encoding='utf-8')
    assert 'struct pd10_kif_bo {\n struct sgxws_bo_impl base;' in backend, 'struct pd10_kif_bo must embed struct sgxws_bo_impl base as first field'
    link = backend.split('static void pd10_link_bo(', 1)[1].split('\n}', 1)[0]
    publish = backend.split('static void pd10_set_bo(', 1)[1].split('\n}', 1)[0]
    assert 'kb->base.kif = &pd10_kif;' in link, 'BOs must provide kif for sgxws_bo_wait/kms_handle'
    assert 'bo->impl = &kb->base;' in publish, 'BOs must expose the stable implementation'
    for begin, end in (('static int pd10_bo_alloc(', 'static void pd10_bo_free('),
                       ('static int pd10_bo_import(', 'static int pd10_bo_export(')):
        entry = backend.split(begin, 1)[1].split(end, 1)[0]
        assert 'pd10_link_bo(kd, kb);' in entry and 'pd10_set_bo(bo, kb);' in entry
    assert 'bo->impl = NULL;' in backend, 'sgx_pd10_backend.c must clear bo->impl in pd10_bo_free()'
    smoke = (P / 'pd10-mesa-smoke.c').read_text(encoding='utf-8')
    assert 'EGL_NATIVE_VISUAL_ID' in smoke, 'pd10-mesa-smoke.c must pin EGL_NATIVE_VISUAL_ID=XRGB8888'
    assert 'eglGetConfigAttrib' in smoke and 'CLEAR_RGB565' in smoke, 'pd10-mesa-smoke.c must match visual ID via eglGetConfigAttrib and verify RGB565'

    cc = shlex.split(os.environ.get('CC', 'cc'))
    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        src = tmp / 'winsys_test.c'
        exe = tmp / 'winsys_test'
        src.write_text(HARNESS, encoding='utf-8')
        subprocess.run(
            [*cc, '-std=gnu11', '-O2', '-Wall', '-Wextra', '-Werror',
             '-I', str(P), str(src), str(P / 'sgx_winsys_pd10.c'), '-o', str(exe)],
            check=True,
        )
        subprocess.run([str(exe)], check=True)

    print('PASS: Stage 3 SGX531 IRQ wait_queue, GEM mmap/BO_WAIT/SUBMIT_JOB uAPI, and Mesa winsys verified')


if __name__ == '__main__':
    main()
