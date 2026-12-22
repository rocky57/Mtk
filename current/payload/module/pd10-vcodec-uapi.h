/* SPDX-License-Identifier: GPL-2.0-only WITH Linux-syscall-note */
/* Userspace/kernel UAPI contract for the dormant PD10 Vcodec + M4U/JPEG driver.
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

struct pd10_vcodec_info {
	__u32 abi_version;
	__u32 caps;
	__u32 m4u_aperture_bytes;
	__u32 m4u_mapped_pages;
	__u32 vdec_irq_hits;
	__u32 venc_irq_hits;
	__u32 m4u_fault_hits;
	__u32 reserved;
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

#define PD10_VCODEC_IOC_MAGIC 'V'
#define PD10_VCODEC_IOCTL_INFO       _IOR(PD10_VCODEC_IOC_MAGIC, 0x01, struct pd10_vcodec_info)
#define PD10_VCODEC_IOCTL_HW_LOCK    _IOW(PD10_VCODEC_IOC_MAGIC, 0x02, struct pd10_vcodec_lock_req)
#define PD10_VCODEC_IOCTL_HW_UNLOCK  _IOW(PD10_VCODEC_IOC_MAGIC, 0x03, struct pd10_vcodec_lock_req)
#define PD10_VCODEC_IOCTL_WAIT_IRQ   _IOWR(PD10_VCODEC_IOC_MAGIC, 0x04, struct pd10_vcodec_wait_req)
#define PD10_VCODEC_IOCTL_BUF_ALLOC  _IOWR(PD10_VCODEC_IOC_MAGIC, 0x05, struct pd10_vcodec_buf_req)
#define PD10_VCODEC_IOCTL_BUF_FREE   _IOW(PD10_VCODEC_IOC_MAGIC, 0x06, struct pd10_vcodec_buf_req)

#endif /* PD10_VCODEC_UAPI_H */
