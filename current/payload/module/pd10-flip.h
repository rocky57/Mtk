/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PD10_FLIP_H
#define PD10_FLIP_H
/* Caller holds both coherent allocations through retirement. Zero restores fb0. */
int pd10_dpi_flip(u32 address, u32 *sequence);

#define PD10_MDP_FMT_RGB565   0U
#define PD10_MDP_FMT_I420     1U
#define PD10_MDP_FMT_XRGB8888 2U

/* Hardware MDP blit/CSC (RDMA0 -> PRZ0 -> RGB_ROT0) between contiguous physical buffers. */
int pd10_mdp_blit_phys(u32 src_pa, u32 dst_pa, u32 fmt, u32 w, u32 h, u32 src_stride);
#endif
