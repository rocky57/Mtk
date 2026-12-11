/* SPDX-License-Identifier: GPL-2.0-only WITH Linux-syscall-note */
#ifndef PD10_G2D_V30_H
#define PD10_G2D_V30_H
#include <linux/types.h>
#include <linux/ioctl.h>
#define PD10_G2D_COPY 1U
#define PD10_G2D_BLEND 2U
/* RGB565 tightly packed, dimensions <= 1024 x 600. Only userspace VAs;
 * kernel never accepts physical or DMA addresses. dst is in/out for blend. */
struct pd10_g2d_job { __u32 op, width, height, alpha; __u64 src, dst; };
#define PD10_G2D_CAPS _IOR('N', 0x30, __u32)
#define PD10_G2D_RUN _IOW('N', 0x31, struct pd10_g2d_job)
#endif
