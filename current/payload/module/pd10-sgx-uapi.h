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
#define DRM_PD10_SGX_SUBMIT    0x02
#define DRM_PD10_SGX_BO_READ   0x03
#define DRM_PD10_SGX_RENDER3D  0x04

#define DRM_PD10_SGX_TA_SUBMIT 13

/* A DRM flip event alone cannot carry an error from the atomic update. */
#define DRM_PD10_SGX_KMS_STATUS 23
struct drm_pd10_sgx_kms_status {
	pd10_sgx_u32 fb_id;
	pd10_sgx_u32 vsync;
	pd10_sgx_u32 error; /* positive errno, zero after DPI latched the buffer */
};
#define DRM_IOCTL_PD10_SGX_KMS_STATUS \
	DRM_IOWR(DRM_COMMAND_BASE + DRM_PD10_SGX_KMS_STATUS, struct drm_pd10_sgx_kms_status)

#define PD10_SGX_RENDER3D_SIDE  64U
#define PD10_SGX_RENDER3D_BYTES (PD10_SGX_RENDER3D_SIDE * PD10_SGX_RENDER3D_SIDE * 4U)
#define PD10_SGX_RENDER3D_CLEAR 0U
#define PD10_SGX_RENDER3D_RED   1U
#define PD10_SGX_RENDER3D_GREEN 2U
#define PD10_SGX_RENDER3D_EOT_PROBE 3U /* clear with a diagnostic USSE store */
#define PD10_SGX_RENDER3D_EVENT_PROBE 4U /* unconditional pixel-event diagnostic */
#define PD10_SGX_RENDER3D_ROUTE_PROBE 5U /* pixel-event path markers */
#define PD10_SGX_RENDER3D_BIT3_SET 6U
#define PD10_SGX_RENDER3D_BIT3_CLEAR 7U
#define PD10_SGX_RENDER3D_BIT1_SET 8U
#define PD10_SGX_RENDER3D_BIT1_CLEAR 9U
#define PD10_SGX_RENDER3D_PBE_TILE 10U
#define PD10_SGX_RENDER3D_CLEAR_TRIGGER 11U
#define PD10_SGX_RENDER3D_POLL_ISP 12U
#define PD10_SGX_RENDER3D_ROUTE_TILE 13U
#define PD10_SGX_RENDER3D_NO_MARKER 14U
#define PD10_SGX_RENDER3D_REPEAT_TILE 15U
#define PD10_SGX_RENDER3D_IN0 16U
#define PD10_SGX_RENDER3D_IN1 17U
#define PD10_SGX_RENDER3D_FLAGS 18U
#define PD10_SGX_RENDER3D_CAL 19U
#define PD10_SGX_RENDER3D_TASK 20U
#define PD10_SGX_RENDER3D_REGION 21U
#define PD10_SGX_RENDER3D_CONTROL 22U
#define PD10_SGX_PBE_TILE_SIDE 16U
#define PD10_SGX_PBE_TILE_FILL 0x5aa55aa5U
#define PD10_SGX_PBE_TILE_COLOUR 0xff0000ffU

#define PD10_SGX_SUBMIT_MAX_DWORDS 128U
#define PD10_SGX_PAT_SOLID         0U
#define PD10_SGX_PAT_CHECKER       1U
#define PD10_SGX_PAT_STRIPES       2U
#define PD10_SGX_PAT_TRIANGLE      3U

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

struct drm_pd10_sgx_submit {
	pd10_sgx_u32 out_handle;   /* in: DRM GEM BO handle */
	pd10_sgx_u32 out_offset;   /* in: 4-byte aligned byte offset in BO */
	pd10_sgx_u32 dword_count;  /* in: 1..128 32-bit words (up to 512 B) */
	pd10_sgx_u32 pattern;      /* in: PD10_SGX_PAT_* */
	pd10_sgx_u32 color0;       /* in: primary 32-bit word (2x RGB565 pixels) */
	pd10_sgx_u32 color1;       /* in: secondary 32-bit word */
	pd10_sgx_u32 irq_hits;     /* out: hardware SW_EVENT IRQ count */
	pd10_sgx_u32 bif_int_stat; /* out: EUR_CR_BIF_INT_STAT after kick */
	pd10_sgx_u32 bif_fault;    /* out: EUR_CR_BIF_FAULT after kick */
	pd10_sgx_u32 reserved;     /* in: must be 0 */
};

struct drm_pd10_sgx_bo_read {
	pd10_sgx_u32 handle;   /* in: DRM GEM BO handle */
	pd10_sgx_u32 offset;   /* in: byte offset in BO */
	pd10_sgx_u32 size;     /* in: bytes to copy */
	pd10_sgx_u32 reserved; /* in: must be 0 */
	pd10_sgx_u64 user_ptr; /* in: userspace destination buffer */
};

/* Experimental fixed-size host-tiled ISP/TSP/PBE render into BGRA8888. */
struct drm_pd10_sgx_render3d {
	pd10_sgx_u32 out_handle;   /* in: GEM BO of at least PD10_SGX_RENDER3D_BYTES */
	pd10_sgx_u32 scene;        /* in: PD10_SGX_RENDER3D_* scene selector */
	pd10_sgx_u32 irq_hits;     /* out: PBE end-of-render interrupts */
	pd10_sgx_u32 event_status; /* out: last event status (including IRQ snapshot) */
	pd10_sgx_u32 bif_int_stat; /* out: BIF status */
	pd10_sgx_u32 bif_fault;    /* out: BIF fault address */
	pd10_sgx_u32 reserved[2]; /* 16..21: pair index, output hit mask. Otherwise zero. */
};

#define DRM_IOCTL_PD10_SGX_GET_PARAM \
	DRM_IOWR(DRM_COMMAND_BASE + DRM_PD10_SGX_GET_PARAM, struct drm_pd10_sgx_param)
#define DRM_IOCTL_PD10_SGX_BO_CREATE \
	DRM_IOWR(DRM_COMMAND_BASE + DRM_PD10_SGX_BO_CREATE, struct drm_pd10_sgx_bo_create)
#define DRM_IOCTL_PD10_SGX_SUBMIT \
	DRM_IOWR(DRM_COMMAND_BASE + DRM_PD10_SGX_SUBMIT, struct drm_pd10_sgx_submit)
#define DRM_IOCTL_PD10_SGX_BO_READ \
	DRM_IOWR(DRM_COMMAND_BASE + DRM_PD10_SGX_BO_READ, struct drm_pd10_sgx_bo_read)

#define DRM_IOCTL_PD10_SGX_RENDER3D \
	DRM_IOWR(DRM_COMMAND_BASE + DRM_PD10_SGX_RENDER3D, struct drm_pd10_sgx_render3d)


/* ABI 1. Independent 64x64 outputs. No user-provided GPU addresses. */
#define PD10_SGX_ABI 1U
#define PD10_SGX_CAP_TRI64 1U
#define PD10_SGX_BATCH_MAX 4U
struct pd10_sgx_caps {
 pd10_sgx_u32 version, flags, side, max_jobs;
};
struct pd10_sgx_stats {
 pd10_sgx_u32 version, jobs, failures, last_irq;
};
struct pd10_sgx_triangle {
 pd10_sgx_u32 handle, rgb, xy[6];
};
struct pd10_sgx_batch {
 pd10_sgx_u32 version, count, completed, reserved;
 struct pd10_sgx_triangle jobs[PD10_SGX_BATCH_MAX];
};
struct pd10_sgx_upload {
 pd10_sgx_u32 version, handle, offset, size;
 pd10_sgx_u64 user_ptr;
};
#define DRM_PD10_SGX_GET_CAPS 5
#define DRM_PD10_SGX_BO_WRITE 6
#define DRM_PD10_SGX_RENDER_BATCH 7
#define DRM_PD10_SGX_GET_STATS 8
#define DRM_IOCTL_PD10_SGX_GET_CAPS DRM_IOWR(DRM_COMMAND_BASE+5, struct pd10_sgx_caps)
#define DRM_IOCTL_PD10_SGX_BO_WRITE DRM_IOWR(DRM_COMMAND_BASE+6, struct pd10_sgx_upload)
#define DRM_IOCTL_PD10_SGX_RENDER_BATCH DRM_IOWR(DRM_COMMAND_BASE+7, struct pd10_sgx_batch)
#define DRM_IOCTL_PD10_SGX_GET_STATS DRM_IOWR(DRM_COMMAND_BASE+8, struct pd10_sgx_stats)

/* ABI 1, tightly packed BGRA8888. BO includes guard rows beyond the clip. */
#define PD10_SGX_CAP_FRAME 2U
#define DRM_PD10_SGX_FRAME 9
#define PD10_FRAME_BLEND 1U
#define PD10_FRAME_TEXTURE 2U
struct pd10_sgx_frame {
	pd10_sgx_u32 version, width, height, background;
	pd10_sgx_u32 flags, alpha, texture_handle, reserved;
	struct pd10_sgx_triangle triangle;
	pd10_sgx_u32 irq, event, bif_status, bif_fault;
};
#define DRM_IOCTL_PD10_SGX_FRAME DRM_IOWR(DRM_COMMAND_BASE+9, struct pd10_sgx_frame)
/* SGX531 compositor. All objects belong to the submitting DRM file. */
#define PD10_CAP_SCENE 4U
#define PD10_RECT_MAX 32U
#define PD10_RGB565_OUT 4U
#define PD10_RGB565_IN 8U
#define PD10_LINEAR 16U
struct pd10_rect { pd10_sgx_u32 x,y,w,h,rgba; };
struct pd10_scene {
 pd10_sgx_u32 version, target, texture, flags, background, count, ticket, reserved;
 struct pd10_rect rects[PD10_RECT_MAX];
};
struct pd10_wait { pd10_sgx_u32 ticket, timeout_ms, irq, bif, fault, elapsed_us; };
struct pd10_present { pd10_sgx_u32 ticket, sequence; };
#define DRM_PD10_SGX_SUBMIT_BATCH 10
#define DRM_PD10_SGX_WAIT_JOB 11
#define DRM_PD10_SGX_PRESENT 12
#define DRM_IOCTL_PD10_SGX_SUBMIT_BATCH DRM_IOWR(DRM_COMMAND_BASE+10,struct pd10_scene)
#define DRM_IOCTL_PD10_SGX_WAIT_JOB DRM_IOWR(DRM_COMMAND_BASE+11,struct pd10_wait)
#define DRM_IOCTL_PD10_SGX_PRESENT DRM_IOWR(DRM_COMMAND_BASE+12,struct pd10_present)

/* Experimental TA kick ioctl for SGX531 (BIF_TA_REQ_BASE + USE0/10 + TA_KICK). */
struct drm_pd10_sgx_ta_submit {
	pd10_sgx_u32 ta_handle;    /* in: GEM BO containing packed TA input */
	pd10_sgx_u32 request_base; /* in: BIF_TA_REQ_BASE (1 MiB aligned) */
	pd10_sgx_u32 pds_va;       /* in: PDS execution heap base VA */
	pd10_sgx_u32 use0_va;      /* in: pixel USE code base 0 VA */
	pd10_sgx_u32 use10_va;     /* in: vertex USE code base 10 VA */
	pd10_sgx_u32 irq_hits;     /* out: TA_FINISHED IRQ count */
	pd10_sgx_u32 event_status; /* out: EVENT_STATUS snapshot */
	pd10_sgx_u32 bif_int_stat; /* out: BIF_INT_STAT after kick */
	pd10_sgx_u32 bif_fault;    /* out: BIF_FAULT after kick */
	pd10_sgx_u32 reserved[3];  /* in: must be 0 */
};

#define DRM_IOCTL_PD10_SGX_TA_SUBMIT \
	DRM_IOWR(DRM_COMMAND_BASE + DRM_PD10_SGX_TA_SUBMIT, struct drm_pd10_sgx_ta_submit)

/* Faza 2: per-context DRM queue, fence sync, GPU recovery, and USSE shader exec. */
#define PD10_CAP_CTX_QUEUE      8U
#define PD10_CAP_RECOVERY       16U
#define PD10_CAP_SHADER_SUBMIT  32U

#define DRM_PD10_SGX_CTX_CREATE  14
#define DRM_PD10_SGX_CTX_DESTROY 15
#define DRM_PD10_SGX_WAIT_FENCE  16
#define DRM_PD10_SGX_RECOVER     17
#define DRM_PD10_SGX_SHADER_EXEC 18

#define PD10_SGX_SHADER_MAX_DWORDS 32U

struct drm_pd10_sgx_ctx {
	pd10_sgx_u32 version;     /* in: PD10_SGX_ABI */
	pd10_sgx_u32 flags;       /* in: must be 0 */
	pd10_sgx_u32 ctx_id;      /* out (create) / in (destroy): 1..8 */
	pd10_sgx_u32 reset_count; /* out: device reset epoch */
};

struct drm_pd10_sgx_wait_fence {
	pd10_sgx_u32 version;         /* in: PD10_SGX_ABI */
	pd10_sgx_u32 ctx_id;          /* in: 1..8 */
	pd10_sgx_u32 fence;           /* in: target fence value */
	pd10_sgx_u32 timeout_ms;      /* in: 0..2000 ms */
	pd10_sgx_u32 completed_fence; /* out: latest completed fence */
	pd10_sgx_u32 reset_count;     /* out: device reset epoch */
	pd10_sgx_u32 bif_int_stat;    /* out: last context BIF status */
	pd10_sgx_u32 bif_fault;       /* out: last context BIF fault */
};

struct drm_pd10_sgx_recover {
	pd10_sgx_u32 version;         /* in: PD10_SGX_ABI */
	pd10_sgx_u32 flags;           /* in: must be 0 */
	pd10_sgx_u32 reset_count;     /* out: incremented reset epoch */
	pd10_sgx_u32 pre_bif_stat;    /* out: BIF_INT_STAT before reset */
	pd10_sgx_u32 pre_bif_fault;   /* out: BIF_FAULT before reset */
	pd10_sgx_u32 post_core_id;    /* out: CORE_ID readback after reset */
	pd10_sgx_u32 post_core_rev;   /* out: CORE_REV readback after reset */
	pd10_sgx_u32 post_bif_stat;   /* out: BIF_INT_STAT after reset */
	pd10_sgx_u32 post_bif_fault;  /* out: BIF_FAULT after reset */
	pd10_sgx_u32 post_clkstat;    /* out: CLKGATESTATUS after reset */
};

struct drm_pd10_sgx_shader_exec {
	pd10_sgx_u32 version;       /* in: PD10_SGX_ABI */
	pd10_sgx_u32 ctx_id;        /* in: 0 (no ctx) or 1..8 */
	pd10_sgx_u32 out_handle;    /* in: GEM BO (>= 64x64 BGRA8888) */
	pd10_sgx_u32 background;    /* in: 24-bit 0xRRGGBB background */
	pd10_sgx_u32 temps;         /* in: 0..16 USSE temp registers */
	pd10_sgx_u32 shader_dwords; /* in: even, 2..32 dwords (1..16 USSE insts) */
	pd10_sgx_u32 flags;         /* in: must be 0 */
	pd10_sgx_u32 reserved;      /* in: must be 0 */
	pd10_sgx_u32 shader[PD10_SGX_SHADER_MAX_DWORDS]; /* in: USSE (lo, hi) pairs */
	pd10_sgx_u32 fence;         /* out: completed context fence */
	pd10_sgx_u32 irq_hits;      /* out: PBE end-of-render IRQ count */
	pd10_sgx_u32 event_status;  /* out: EVENT_STATUS snapshot */
	pd10_sgx_u32 bif_int_stat;  /* out: BIF_INT_STAT */
	pd10_sgx_u32 bif_fault;     /* out: BIF_FAULT */
	pd10_sgx_u32 elapsed_us;    /* out: execution time in microseconds */
};

#define DRM_IOCTL_PD10_SGX_CTX_CREATE \
	DRM_IOWR(DRM_COMMAND_BASE + DRM_PD10_SGX_CTX_CREATE, struct drm_pd10_sgx_ctx)
#define DRM_IOCTL_PD10_SGX_CTX_DESTROY \
	DRM_IOWR(DRM_COMMAND_BASE + DRM_PD10_SGX_CTX_DESTROY, struct drm_pd10_sgx_ctx)
#define DRM_IOCTL_PD10_SGX_WAIT_FENCE \
	DRM_IOWR(DRM_COMMAND_BASE + DRM_PD10_SGX_WAIT_FENCE, struct drm_pd10_sgx_wait_fence)
#define DRM_IOCTL_PD10_SGX_RECOVER \
	DRM_IOWR(DRM_COMMAND_BASE + DRM_PD10_SGX_RECOVER, struct drm_pd10_sgx_recover)
#define DRM_IOCTL_PD10_SGX_SHADER_EXEC \
	DRM_IOWR(DRM_COMMAND_BASE + DRM_PD10_SGX_SHADER_EXEC, struct drm_pd10_sgx_shader_exec)

/* Stage 3 (Mesa Gallium winsys): zero-copy GEM mmap, unified TA->3D job, BO wait, PRIME scanout. */
#define PD10_CAP_MESA_WINSYS     64U
#define PD10_CAP_PRIME_SCANOUT   128U

#define DRM_PD10_SGX_BO_MMAP     19
#define DRM_PD10_SGX_SUBMIT_JOB  20
#define DRM_PD10_SGX_BO_WAIT     21
#define DRM_PD10_SGX_BO_INFO     22

#define PD10_BO_INFO_CONTIG      1U
#define PD10_BO_INFO_SCANOUT_OK  2U

#define PD10_JOB_FLAG_TA           1U
#define PD10_JOB_FLAG_3D           2U
#define PD10_JOB_FLAG_ZLS          4U
#define PD10_JOB_FLAG_AUTO_RECOVER 8U
#define PD10_JOB_FLAG_HOST_TILED   16U

struct drm_pd10_sgx_bo_mmap {
	pd10_sgx_u32 version;  /* in: PD10_SGX_ABI */
	pd10_sgx_u32 handle;   /* in: GEM BO handle */
	pd10_sgx_u32 flags;    /* in: must be 0 */
	pd10_sgx_u32 reserved; /* in: must be 0 */
	pd10_sgx_u64 offset;   /* out: fake mmap offset for mmap(drm_fd, ...) */
};

struct drm_pd10_sgx_submit_job {
	pd10_sgx_u32 version;      /* in: PD10_SGX_ABI */
	pd10_sgx_u32 ctx_id;       /* in: 0 or 1..8 */
	pd10_sgx_u32 flags;        /* in: PD10_JOB_FLAG_* */
	pd10_sgx_u32 ta_handle;    /* in: GEM BO with TA command stream + region headers */
	pd10_sgx_u32 rt_handle;    /* in: GEM BO for 3D render target */
	pd10_sgx_u32 zls_handle;   /* in: optional GEM BO for depth/stencil (0 if unused) */
	pd10_sgx_u32 width;        /* in: target width (64..1024) */
	pd10_sgx_u32 height;       /* in: target height (64..600) */
	pd10_sgx_u32 clear_argb;   /* in: 0xAARRGGBB background clear */
	pd10_sgx_u32 request_base; /* in: BIF_TA_REQ_BASE (1 MiB aligned) */
	pd10_sgx_u32 pds_va;       /* in: PDS heap base VA */
	pd10_sgx_u32 use0_va;      /* in: pixel USE base 0 VA */
	pd10_sgx_u32 use10_va;     /* in: vertex USE base 10 VA */
	pd10_sgx_u32 timeout_ms;   /* in: 0 (default) or 1..2000 ms */
	pd10_sgx_u32 fence;        /* out: completed context fence */
	pd10_sgx_u32 ta_irq_hits;  /* out: TA_FINISHED IRQ count */
	pd10_sgx_u32 r3d_irq_hits; /* out: PBE_END IRQ count */
	pd10_sgx_u32 bif_int_stat; /* out: BIF_INT_STAT */
	pd10_sgx_u32 bif_fault;    /* out: BIF_FAULT */
	pd10_sgx_u32 elapsed_us;   /* out: total execution time in microseconds */
};

struct drm_pd10_sgx_bo_wait {
	pd10_sgx_u32 version;     /* in: PD10_SGX_ABI */
	pd10_sgx_u32 handle;      /* in: GEM BO handle */
	pd10_sgx_u32 timeout_ms;  /* in: 0..2000 ms */
	pd10_sgx_u32 flags;       /* in: must be 0 */
	pd10_sgx_u32 busy;        /* out: 0 if idle */
	pd10_sgx_u32 reset_count; /* out: device reset epoch */
};

struct drm_pd10_sgx_bo_info {
	pd10_sgx_u32 version;  /* in: PD10_SGX_ABI */
	pd10_sgx_u32 handle;   /* in: GEM BO handle (created or PRIME-imported) */
	pd10_sgx_u32 gpu_va;   /* out: 28-bit BIF GPU virtual address */
	pd10_sgx_u32 dma_addr; /* out: 32-bit DMA physical address */
	pd10_sgx_u32 size;     /* out: allocated size in bytes */
	pd10_sgx_u32 flags;    /* out: PD10_BO_INFO_* */
};

#define DRM_IOCTL_PD10_SGX_BO_MMAP \
	DRM_IOWR(DRM_COMMAND_BASE + DRM_PD10_SGX_BO_MMAP, struct drm_pd10_sgx_bo_mmap)
#define DRM_IOCTL_PD10_SGX_SUBMIT_JOB \
	DRM_IOWR(DRM_COMMAND_BASE + DRM_PD10_SGX_SUBMIT_JOB, struct drm_pd10_sgx_submit_job)
#define DRM_IOCTL_PD10_SGX_BO_WAIT \
	DRM_IOWR(DRM_COMMAND_BASE + DRM_PD10_SGX_BO_WAIT, struct drm_pd10_sgx_bo_wait)
#define DRM_IOCTL_PD10_SGX_BO_INFO \
	DRM_IOWR(DRM_COMMAND_BASE + DRM_PD10_SGX_BO_INFO, struct drm_pd10_sgx_bo_info)

#endif
