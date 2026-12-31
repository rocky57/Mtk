/* SPDX-License-Identifier: GPL-2.0-only */
/* Userspace client skeleton for MT6575 /dev/pd10-vcodec (MDP blit/scale/CSC + MFV DBK).
 * Ready to wire into pd10-media / HA camera / YouTube once M18_* passes and MDP ioctl lands. */
#ifndef PD10_VCODEC_MDP_H
#define PD10_VCODEC_MDP_H

#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>
#include "../module/pd10-vcodec-uapi.h"

struct pd10_vcodec_buf {
	uint32_t handle;
	uint32_t iova;
	uint32_t size;
	void *map;
};

struct pd10_vcodec_ctx {
	int fd;
	struct pd10_vcodec_info info;
};

static inline uint32_t pd10_vcodec_align_4k(uint32_t n)
{
	return (n + 4095U) & ~4095U;
}

static inline int pd10_vcodec_open(struct pd10_vcodec_ctx *ctx)
{
	if (!ctx) return -EINVAL;
	memset(ctx, 0, sizeof(*ctx));
#ifdef O_CLOEXEC
	ctx->fd = open("/dev/pd10-vcodec", O_RDWR | O_CLOEXEC);
#else
	ctx->fd = open("/dev/pd10-vcodec", O_RDWR);
	if (ctx->fd >= 0) (void)fcntl(ctx->fd, F_SETFD, FD_CLOEXEC);
#endif
	if (ctx->fd < 0) return -errno;
	if (ioctl(ctx->fd, PD10_VCODEC_IOCTL_INFO, &ctx->info) != 0) {
		int err = -errno;
		close(ctx->fd);
		ctx->fd = -1;
		return err;
	}
	return 0;
}

static inline void pd10_vcodec_close(struct pd10_vcodec_ctx *ctx)
{
	if (!ctx || ctx->fd < 0) return;
	close(ctx->fd);
	ctx->fd = -1;
}

static inline int pd10_vcodec_buf_alloc(struct pd10_vcodec_ctx *ctx, uint32_t bytes,
					struct pd10_vcodec_buf *out)
{
	if (!ctx || ctx->fd < 0 || !out || !bytes) return -EINVAL;
	memset(out, 0, sizeof(*out));
	struct pd10_vcodec_buf_req req;
	memset(&req, 0, sizeof(req));
	req.size = pd10_vcodec_align_4k(bytes);
	if (ioctl(ctx->fd, PD10_VCODEC_IOCTL_BUF_ALLOC, &req) != 0)
		return -errno;
	void *m = mmap(NULL, req.size, PROT_READ | PROT_WRITE, MAP_SHARED,
		       ctx->fd, (off_t)req.handle * 4096L);
	if (m == MAP_FAILED) {
		int err = -errno;
		(void)ioctl(ctx->fd, PD10_VCODEC_IOCTL_BUF_FREE, &req);
		return err;
	}
	out->handle = req.handle;
	out->iova = req.iova;
	out->size = req.size;
	out->map = m;
	return 0;
}

static inline void pd10_vcodec_buf_free(struct pd10_vcodec_ctx *ctx, struct pd10_vcodec_buf *b)
{
	if (!b) return;
	if (b->map && b->size) {
		munmap(b->map, b->size);
		b->map = NULL;
	}
	if (ctx && ctx->fd >= 0 && b->handle) {
		struct pd10_vcodec_buf_req req;
		memset(&req, 0, sizeof(req));
		req.handle = b->handle;
		(void)ioctl(ctx->fd, PD10_VCODEC_IOCTL_BUF_FREE, &req);
	}
	b->handle = 0;
	b->iova = 0;
	b->size = 0;
}

/* Compute exact MT6575 PRZ0 step ratio (matches libmhalmdp.so RESZ_I::_Config). */
static inline uint32_t pd10_mdp_calc_ratio(uint32_t src_dim, uint32_t dst_dim)
{
	if (src_dim <= 1U || dst_dim <= 1U || src_dim == dst_dim)
		return 0x00100000U;
	uint64_t num = ((uint64_t)(src_dim - 1U) << 20) + (uint64_t)((dst_dim - 1U) / 2U);
	return (uint32_t)(num / (uint64_t)(dst_dim - 1U));
}

static inline int pd10_vcodec_mdp_i420_to_rgb565(struct pd10_vcodec_ctx *ctx,
						const struct pd10_vcodec_buf *src,
						const struct pd10_vcodec_buf *dst,
						uint32_t src_w, uint32_t src_h,
						uint32_t dst_w, uint32_t dst_h,
						uint32_t timeout_ms)
{
	if (!ctx || ctx->fd < 0 || !src || !dst) return -EINVAL;
	if (!(ctx->info.caps & PD10_VCODEC_CAP_MDP_BLIT)) return -ENOSYS;
	struct pd10_vcodec_mdp_req req;
	memset(&req, 0, sizeof(req));
	req.src_handle = src->handle;
	req.dst_handle = dst->handle;
	req.src_fmt = PD10_VCODEC_FMT_I420;
	req.dst_fmt = PD10_VCODEC_FMT_RGB565;
	req.src_w = src_w;
	req.src_h = src_h;
	req.src_stride = src_w;
	req.u_offset = src_w * src_h;
	req.v_offset = req.u_offset + (req.u_offset / 4U);
	req.dst_w = dst_w;
	req.dst_h = dst_h;
	req.timeout_ms = timeout_ms ? timeout_ms : 250U;
	return ioctl(ctx->fd, PD10_VCODEC_IOCTL_MDP_BLIT, &req) == 0 ? 0 : -errno;
}

static inline int pd10_vcodec_mfv_dbk(struct pd10_vcodec_ctx *ctx,
				      const struct pd10_vcodec_buf *pic,
				      const struct pd10_vcodec_buf *mb_info,
				      const struct pd10_vcodec_buf *work,
				      const struct pd10_vcodec_buf *fw,
				      uint32_t mb_w, uint32_t mb_h,
				      uint32_t profile_idc, uint32_t timeout_ms)
{
	if (!ctx || ctx->fd < 0 || !pic || !mb_info || !work || !fw) return -EINVAL;
	if (!(ctx->info.caps & PD10_VCODEC_CAP_MFV_DBK)) return -ENOSYS;
	struct pd10_vcodec_mfv_dbk_req req;
	memset(&req, 0, sizeof(req));
	req.pic_handle = pic->handle;
	req.mb_info_handle = mb_info->handle;
	req.work_handle = work->handle;
	req.fw_handle = fw->handle;
	req.mb_w = mb_w;
	req.mb_h = mb_h;
	req.rows_px = mb_h * 16U;
	req.profile_idc = profile_idc;
	req.timeout_ms = timeout_ms ? timeout_ms : 250U;
	return ioctl(ctx->fd, PD10_VCODEC_IOCTL_MFV_DBK, &req) == 0 ? 0 : -errno;
}

#endif /* PD10_VCODEC_MDP_H */
