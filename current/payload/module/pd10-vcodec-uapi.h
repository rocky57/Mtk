/* SPDX-License-Identifier: GPL-2.0-only WITH Linux-syscall-note */
/* Userspace/kernel UAPI contract for the PD10 Vcodec + M4U/JPEG driver.
 * Fixed-width fields only; zero pointer sizes or ABI drift across 32/64-bit hosts. */
#ifndef PD10_VCODEC_UAPI_H
#define PD10_VCODEC_UAPI_H

#ifdef __KERNEL__
#include <linux/ioctl.h>
#include <linux/types.h>
#elif defined(__linux__)
#include <linux/types.h>
#include <sys/ioctl.h>
#else
#include <stdint.h>
#include <sys/ioctl.h>
typedef uint8_t  __u8;
typedef uint16_t __u16;
typedef uint32_t __u32;
typedef uint64_t __u64;
#endif

#define PD10_VCODEC_ABI_VERSION 1U

#define PD10_VCODEC_SLOT_VDEC   0U
#define PD10_VCODEC_SLOT_VENC   1U
#define PD10_VCODEC_SLOT_JPEG   2U
#define PD10_VCODEC_SLOT_COUNT  3U

#define PD10_VCODEC_CAP_VDEC_MMIO  (1U << 0)
#define PD10_VCODEC_CAP_VENC_MMIO  (1U << 1)
#define PD10_VCODEC_CAP_LARB2_M4U  (1U << 2)
#define PD10_VCODEC_CAP_M4U_ACTIVE (1U << 3)
#define PD10_VCODEC_CAP_JPEG_PARSE (1U << 4)
#define PD10_VCODEC_CAP_JPEG_MMIO  (1U << 5)
#define PD10_VCODEC_CAP_REG_IO     (1U << 6)
#define PD10_VCODEC_CAP_MMAP_BUF   (1U << 7)
#define PD10_VCODEC_CAP_FHD_1080P  (1U << 8)
#define PD10_VCODEC_CAP_CACHE_SYNC (1U << 9)
#define PD10_VCODEC_CAP_MDP_BLIT   (1U << 10)
#define PD10_VCODEC_CAP_MFV_DBK    (1U << 11)

struct pd10_vcodec_info {
	__u32 abi_version;
	__u32 caps;
	__u32 m4u_aperture_bytes;
	__u32 m4u_mapped_pages;
	__u32 vdec_irq_hits;
	__u32 venc_irq_hits;
	__u32 m4u_fault_hits;
	__u32 jpeg_irq_hits;
};

struct pd10_vcodec_lock_req {
	__u32 slot;       /* PD10_VCODEC_SLOT_* */
	__u32 timeout_ms; /* bounded [1..5000] */
};

struct pd10_vcodec_wait_req {
	__u32 slot;       /* PD10_VCODEC_SLOT_* */
	__u32 timeout_ms; /* bounded [1..5000] */
	__u32 irq_status; /* out: latched HW status */
	__u32 flags;      /* out: 1=timed_out */
};

struct pd10_vcodec_buf_req {
	__u32 size;       /* in: bytes (4 KiB aligned, <= 4 MiB) */
	__u32 handle;     /* out/in: driver-assigned buffer handle */
	__u32 iova;       /* out: M4U IOVA (or DMA PA in bypass mode) */
	__u32 flags;      /* in: 0 = bypass/M4U default */
};

#define PD10_VCODEC_REG_READ    0U
#define PD10_VCODEC_REG_WRITE   1U

struct pd10_vcodec_reg_req {
	__u32 slot;       /* in: PD10_VCODEC_SLOT_VDEC/VENC/JPEG (must hold HW_LOCK) */
	__u32 offset;     /* in: 4-byte aligned register offset < 0x1000 */
	__u32 value;      /* in (write) / out (read) */
	__u32 flags;      /* in: PD10_VCODEC_REG_READ or PD10_VCODEC_REG_WRITE */
};

struct pd10_vcodec_jpeg_req {
	__u32 src_handle; /* in: BUF_ALLOC handle containing baseline SOF0 JPEG */
	__u32 src_size;   /* in: valid JPEG bytes <= buffer size */
	__u32 tbl_handle; /* in: BUF_ALLOC handle (>= 4 KiB) for 2 KiB HW decode table */
	__u32 timeout_ms; /* in: bounded [1..5000] */
	__u32 int_status; /* out: latched JPG_CODEC +0x74 INT_STA */
	__u32 hw_status;  /* out: JPG_CODEC +0x78 STATUS */
	__u32 mcu_cnt;    /* out: JPG_CODEC +0x94 MCU_CNT */
	__u32 file_brp;   /* out: JPG_CODEC +0x48 FILE_BRP */
};

#define PD10_VCODEC_SYNC_TO_DEVICE   0U
#define PD10_VCODEC_SYNC_FROM_DEVICE 1U

struct pd10_vcodec_sync_req {
	__u32 handle;     /* in: BUF_ALLOC handle owned by fd */
	__u32 offset;     /* in: byte offset within buffer */
	__u32 size;       /* in: bytes to sync (0 = full remaining buffer) */
	__u32 dir;        /* in: PD10_VCODEC_SYNC_TO_DEVICE / FROM_DEVICE */
};

#define PD10_VCODEC_FMT_RGB565   0U
#define PD10_VCODEC_FMT_I420     1U
#define PD10_VCODEC_FMT_XRGB8888 2U

/* Hardware MDP blit/scale/CSC (RDMA0 -> PRZ0 -> RGB_ROT0). */
struct pd10_vcodec_mdp_req {
	__u32 src_handle; /* in: BUF_ALLOC handle containing RGB565 or I420 YUV */
	__u32 dst_handle; /* in: BUF_ALLOC handle for RGB565 output */
	__u32 src_fmt;    /* in: PD10_VCODEC_FMT_RGB565 or PD10_VCODEC_FMT_I420 */
	__u32 dst_fmt;    /* in: PD10_VCODEC_FMT_RGB565 */
	__u32 src_w;      /* in: source width in pixels (16..1920, even) */
	__u32 src_h;      /* in: source height in pixels (16..1088, even) */
	__u32 src_stride; /* in: Y/RGB565 row stride in bytes */
	__u32 u_offset;   /* in: byte offset of U plane in src_handle (I420) */
	__u32 v_offset;   /* in: byte offset of V plane in src_handle (I420) */
	__u32 dst_w;      /* in: target width in pixels (16..1920, even) */
	__u32 dst_h;      /* in: target height in pixels (16..1088, even) */
	__u32 timeout_ms; /* in: bounded [1..5000] */
};

/* Hardware MFV RISC H.264 in-loop deblocking filter (0xc2084000). */
struct pd10_vcodec_mfv_dbk_req {
	__u32 pic_handle;     /* in: BUF_ALLOC handle containing I420 Y/U/V (in-place) */
	__u32 mb_info_handle; /* in: BUF_ALLOC handle with per-MB bS/QP metadata */
	__u32 work_handle;    /* in: BUF_ALLOC handle for MFV DBK line buffer */
	__u32 fw_handle;      /* in: BUF_ALLOC handle with h264_dec_hp_inst_pac */
	__u32 mb_w;           /* in: picture width in macroblocks (1..120) */
	__u32 mb_h;           /* in: picture height in macroblocks (1..68) */
	__u32 rows_px;        /* in: rows to filter in pixels (0 = full mb_h*16) */
	__u32 profile_idc;    /* in: 66=Baseline (+0xfe8=0), >66=Main/High (+0xfe8=1) */
	__u32 timeout_ms;     /* in: bounded [1..5000] */
	__u32 irq_status;     /* out: latched MFV +0x10 status */
};

#define PD10_VCODEC_IOC_MAGIC 'V'
#define PD10_VCODEC_IOCTL_INFO       _IOR(PD10_VCODEC_IOC_MAGIC, 0x01, struct pd10_vcodec_info)
#define PD10_VCODEC_IOCTL_HW_LOCK    _IOW(PD10_VCODEC_IOC_MAGIC, 0x02, struct pd10_vcodec_lock_req)
#define PD10_VCODEC_IOCTL_HW_UNLOCK  _IOW(PD10_VCODEC_IOC_MAGIC, 0x03, struct pd10_vcodec_lock_req)
#define PD10_VCODEC_IOCTL_WAIT_IRQ   _IOWR(PD10_VCODEC_IOC_MAGIC, 0x04, struct pd10_vcodec_wait_req)
#define PD10_VCODEC_IOCTL_BUF_ALLOC  _IOWR(PD10_VCODEC_IOC_MAGIC, 0x05, struct pd10_vcodec_buf_req)
#define PD10_VCODEC_IOCTL_BUF_FREE   _IOW(PD10_VCODEC_IOC_MAGIC, 0x06, struct pd10_vcodec_buf_req)
#define PD10_VCODEC_IOCTL_REG_RW     _IOWR(PD10_VCODEC_IOC_MAGIC, 0x07, struct pd10_vcodec_reg_req)
#define PD10_VCODEC_IOCTL_JPEG_DEC   _IOWR(PD10_VCODEC_IOC_MAGIC, 0x08, struct pd10_vcodec_jpeg_req)
#define PD10_VCODEC_IOCTL_CACHE_SYNC _IOW(PD10_VCODEC_IOC_MAGIC, 0x09, struct pd10_vcodec_sync_req)
#define PD10_VCODEC_IOCTL_MDP_BLIT   _IOWR(PD10_VCODEC_IOC_MAGIC, 0x0a, struct pd10_vcodec_mdp_req)
#define PD10_VCODEC_IOCTL_MFV_DBK    _IOWR(PD10_VCODEC_IOC_MAGIC, 0x0b, struct pd10_vcodec_mfv_dbk_req)

#endif /* PD10_VCODEC_UAPI_H */
