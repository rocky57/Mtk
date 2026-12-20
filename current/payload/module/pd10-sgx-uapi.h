/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PD10_SGX_UAPI_H
#define PD10_SGX_UAPI_H

#ifdef __KERNEL__
#include <linux/types.h>
#include <drm/drm.h>
typedef __u32 pd10_sgx_u32;
typedef __u64 pd10_sgx_u64;
#else
#include <stdint.h>
#include <sys/ioctl.h>
typedef uint32_t pd10_sgx_u32;
typedef uint64_t pd10_sgx_u64;
#ifndef DRM_IOCTL_BASE
#define DRM_IOCTL_BASE 'd'
#endif
#ifndef DRM_COMMAND_BASE
#define DRM_COMMAND_BASE 0x40
#endif
#ifndef DRM_IOWR
#define DRM_IOWR(nr, type) _IOWR(DRM_IOCTL_BASE, nr, type)
#endif
#endif

#define DRM_PD10_SGX_GET_PARAM 0x00
#define DRM_PD10_SGX_BO_CREATE 0x01

struct drm_pd10_sgx_param {
	pd10_sgx_u32 core_id;
	pd10_sgx_u32 core_rev;
	pd10_sgx_u32 bif_va_bits;
	pd10_sgx_u32 irq;
	pd10_sgx_u32 stage3b_ok;
	pd10_sgx_u32 mm_alloc_pages;
	pd10_sgx_u32 bif_pd_dma;
	pd10_sgx_u32 bif_bank0;
	pd10_sgx_u32 use_code_base0;
	pd10_sgx_u32 reserved;
};

struct drm_pd10_sgx_bo_create {
	pd10_sgx_u32 size;        /* in: requested size in bytes (4 KiB..4 MiB) */
	pd10_sgx_u32 flags;       /* in: must be 0 */
	pd10_sgx_u32 handle;      /* out: GEM handle */
	pd10_sgx_u32 gpu_va;      /* out: 28-bit BIF GPU virtual address */
	pd10_sgx_u32 dma_addr;    /* out: 32-bit DMA physical address */
	pd10_sgx_u32 actual_size; /* out: page-aligned allocated size */
};

#define DRM_IOCTL_PD10_SGX_GET_PARAM \
	DRM_IOWR(DRM_COMMAND_BASE + DRM_PD10_SGX_GET_PARAM, struct drm_pd10_sgx_param)
#define DRM_IOCTL_PD10_SGX_BO_CREATE \
	DRM_IOWR(DRM_COMMAND_BASE + DRM_PD10_SGX_BO_CREATE, struct drm_pd10_sgx_bo_create)

#endif
