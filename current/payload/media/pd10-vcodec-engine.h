/* SPDX-License-Identifier: GPL-2.0-only */
/* Generic PD10 VCodec / MT6575 MDP hardware scaling + I420->RGB565 engine
 * and shared zero-conversion PD56 RGB565 frame transport for all media apps
 * (YouTube, Home Assistant cameras, photos, future video/intercom streams). */
#ifndef PD10_VCODEC_ENGINE_H
#define PD10_VCODEC_ENGINE_H

#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#ifndef O_NOFOLLOW
#define O_NOFOLLOW 0
#endif

#ifndef PD10_VCODEC_UAPI_H
/* Self-contained mirror of module/pd10-vcodec-uapi.h (verified by host _Static_assert). */
#define PD10_VCODEC_CAP_MDP_BLIT (1U << 10)
#define PD10_VCODEC_FMT_RGB565   0U
#define PD10_VCODEC_FMT_I420     1U
#define PD10_VCODEC_FMT_XRGB8888 2U

struct pd10_vcodec_info {
	uint32_t abi_version, caps, m4u_aperture_bytes, m4u_mapped_pages;
	uint32_t vdec_irq_hits, venc_irq_hits, m4u_fault_hits, jpeg_irq_hits;
};
struct pd10_vcodec_buf_req {
	uint32_t size, handle, iova, flags;
};
struct pd10_vcodec_mdp_req {
	uint32_t src_handle, dst_handle, src_fmt, dst_fmt;
	uint32_t src_w, src_h, src_stride, u_offset, v_offset;
	uint32_t dst_w, dst_h, timeout_ms;
};
#define PD10_VCODEC_IOC_MAGIC       'V'
#define PD10_VCODEC_IOCTL_INFO      _IOR(PD10_VCODEC_IOC_MAGIC, 0x01, struct pd10_vcodec_info)
#define PD10_VCODEC_IOCTL_BUF_ALLOC _IOWR(PD10_VCODEC_IOC_MAGIC, 0x05, struct pd10_vcodec_buf_req)
#define PD10_VCODEC_IOCTL_BUF_FREE  _IOW(PD10_VCODEC_IOC_MAGIC, 0x06, struct pd10_vcodec_buf_req)
#define PD10_VCODEC_IOCTL_MDP_BLIT  _IOWR(PD10_VCODEC_IOC_MAGIC, 0x0a, struct pd10_vcodec_mdp_req)
#endif

/* Shared 1024x600 RGB565 live frame format (/run/pd10/media-frame.raw).
 * Seq-lock protocol: writer sets seq = next | 1 (odd), writes pixels, barrier,
 * then sets seq = next (even). Reader rejects odd seq or seq change mid-read. */
#define PD10_MEDIA_FRAME_MAGIC 0x36354450U /* "PD56" little-endian */
#define PD10_MEDIA_FRAME_W     1024U
#define PD10_MEDIA_FRAME_H     600U
#define PD10_MEDIA_FRAME_PIXELS (PD10_MEDIA_FRAME_W * PD10_MEDIA_FRAME_H)
#define PD10_MEDIA_FRAME_FLAG_HW_MDP (1U << 0)
#define PD10_MEDIA_FRAME_FLAG_LIVE   (1U << 1)

struct pd10_media_frame_hdr {
	uint32_t magic;
	uint32_t seq;
	uint32_t width;
	uint32_t height;
	uint32_t x0;
	uint32_t y0;
	uint32_t dw;
	uint32_t dh;
	uint32_t flags;
	uint32_t reserved[7];
};

#define PD10_MEDIA_FRAME_BYTES (sizeof(struct pd10_media_frame_hdr) + (size_t)PD10_MEDIA_FRAME_PIXELS * 2U)

struct pd10_vcodec_dma_buf {
	uint32_t handle;
	uint32_t size;
	void *map;
};

struct pd10_vcodec_engine {
	int fd;
	int hw_mdp;
	uint32_t caps;
	struct pd10_vcodec_dma_buf src;
	struct pd10_vcodec_dma_buf dst;
};

static inline uint32_t pd10_vc_align4k(uint32_t n)
{
	return (n + 4095U) & ~4095U;
}

static inline void pd10_vc_buf_free(int fd, struct pd10_vcodec_dma_buf *b)
{
	if (!b) return;
	if (b->map && b->size) {
		munmap(b->map, b->size);
		b->map = NULL;
	}
	if (fd >= 0 && b->handle) {
		struct pd10_vcodec_buf_req req;
		memset(&req, 0, sizeof(req));
		req.handle = b->handle;
		(void)ioctl(fd, PD10_VCODEC_IOCTL_BUF_FREE, &req);
	}
	b->handle = 0U;
	b->size = 0U;
}

static inline int pd10_vc_buf_ensure(int fd, struct pd10_vcodec_dma_buf *b, uint32_t bytes)
{
	uint32_t need = pd10_vc_align4k(bytes);
	if (fd < 0 || !b || !need || need > 4U * 1024U * 1024U) return -EINVAL;
	if (b->map && b->handle && b->size >= need) return 0;
	pd10_vc_buf_free(fd, b);
	struct pd10_vcodec_buf_req req;
	memset(&req, 0, sizeof(req));
	req.size = need;
	if (ioctl(fd, PD10_VCODEC_IOCTL_BUF_ALLOC, &req) != 0) return -errno;
	void *m = mmap(NULL, req.size, PROT_READ | PROT_WRITE, MAP_SHARED,
		       fd, (off_t)req.handle * 4096L);
	if (m == MAP_FAILED) {
		int err = -errno;
		(void)ioctl(fd, PD10_VCODEC_IOCTL_BUF_FREE, &req);
		return err;
	}
	b->handle = req.handle;
	b->size = req.size;
	b->map = m;
	return 0;
}

static inline void pd10_vcodec_engine_init(struct pd10_vcodec_engine *eng)
{
	if (!eng) return;
	memset(eng, 0, sizeof(*eng));
	eng->fd = -1;
	if (getenv("PD10_VCODEC_CPU_ONLY")) return;
	const char *dev = getenv("PD10_VCODEC_DEV");
	if (!dev || !dev[0]) dev = "/dev/pd10-vcodec";
#ifdef O_CLOEXEC
	int fd = open(dev, O_RDWR | O_CLOEXEC);
#else
	int fd = open(dev, O_RDWR);
	if (fd >= 0) (void)fcntl(fd, F_SETFD, FD_CLOEXEC);
#endif
	if (fd < 0) return;
	struct pd10_vcodec_info info;
	memset(&info, 0, sizeof(info));
	if (ioctl(fd, PD10_VCODEC_IOCTL_INFO, &info) != 0 ||
	    !(info.caps & PD10_VCODEC_CAP_MDP_BLIT)) {
		close(fd);
		return;
	}
	eng->fd = fd;
	eng->caps = info.caps;
	eng->hw_mdp = 1;
}

static inline void pd10_vcodec_engine_close(struct pd10_vcodec_engine *eng)
{
	if (!eng) return;
	pd10_vc_buf_free(eng->fd, &eng->src);
	pd10_vc_buf_free(eng->fd, &eng->dst);
	if (eng->fd >= 0) {
		close(eng->fd);
		eng->fd = -1;
	}
	eng->hw_mdp = 0;
}

static inline uint16_t pd10_vc_yuv_to_rgb565_px(int y, int u, int v)
{
	int c = y - 16;
	int d = u - 128;
	int e = v - 128;
	if (c < 0) c = 0;
	int r = (298 * c + 409 * e + 128) >> 8;
	int g = (298 * c - 100 * d - 208 * e + 128) >> 8;
	int b = (298 * c + 516 * d + 128) >> 8;
	if (r < 0) r = 0; else if (r > 255) r = 255;
	if (g < 0) g = 0; else if (g > 255) g = 255;
	if (b < 0) b = 0; else if (b > 255) b = 255;
	return (uint16_t)(((r & 0xf8) << 8) | ((g & 0xfc) << 3) | (b >> 3));
}

/* CPU fallback: BT.601 I420 -> scaled RGB565 (even dims). */
static inline void pd10_vc_cpu_i420_to_rgb565(
	const uint8_t *y_p, const uint8_t *u_p, const uint8_t *v_p,
	uint32_t y_stride, uint32_t u_stride, uint32_t v_stride,
	uint32_t sw, uint32_t sh, uint16_t *dst, uint32_t dst_stride_px,
	uint32_t dw, uint32_t dh)
{
	if (!y_p || !u_p || !v_p || !dst || !sw || !sh || !dw || !dh) return;
	/* Keep the exact nearest-neighbor positions without a divide per pixel. */
	const uint32_t x_step = sw / dw, x_rem = sw % dw;
	for (uint32_t dy = 0; dy < dh; dy++) {
		uint32_t sy = (uint32_t)((uint64_t)dy * sh / dh);
		const uint8_t *yr = y_p + (size_t)sy * y_stride;
		const uint8_t *ur = u_p + (size_t)(sy >> 1) * u_stride;
		const uint8_t *vr = v_p + (size_t)(sy >> 1) * v_stride;
		uint16_t *out = dst + (size_t)dy * dst_stride_px;
		uint32_t sx = 0;
		uint64_t rem = 0;
		for (uint32_t dx = 0; dx < dw; dx++) {
			out[dx] = pd10_vc_yuv_to_rgb565_px(yr[sx], ur[sx >> 1], vr[sx >> 1]);
			sx += x_step;
			rem += x_rem;
			if (rem >= dw) {
				rem -= dw;
				sx++;
			}
		}
	}
}

/* Compute aspect-preserving even destination rectangle inside max_w x max_h. */
static inline void pd10_vc_fit_even(uint32_t sw, uint32_t sh,
				    uint32_t max_w, uint32_t max_h,
				    uint32_t *dw_out, uint32_t *dh_out,
				    uint32_t *x0_out, uint32_t *y0_out)
{
	uint32_t dw = max_w, dh = max_h;
	if (sw && sh) {
		if ((uint64_t)sw * max_h > (uint64_t)sh * max_w)
			dh = (uint32_t)((uint64_t)sh * max_w / sw);
		else
			dw = (uint32_t)((uint64_t)sw * max_h / sh);
	}
	dw &= ~1U;
	dh &= ~1U;
	if (dw < 16U) dw = 16U;
	if (dh < 16U) dh = 16U;
	if (dw > max_w) dw = max_w & ~1U;
	if (dh > max_h) dh = max_h & ~1U;
	if (dw_out) *dw_out = dw;
	if (dh_out) *dh_out = dh;
	if (x0_out) *x0_out = (max_w - dw) / 2U;
	if (y0_out) *y0_out = (max_h - dh) / 2U;
}

/* Scale & color-convert planar I420 -> RGB565 using hardware MT6575 MDP when available,
 * seamlessly falling back to CPU when /dev/pd10-vcodec is absent or out of bounds.
 * Returns 1 if hardware MDP was used, 0 if CPU fallback was used, <0 on invalid args. */
static inline int pd10_vcodec_engine_i420_to_rgb565(
	struct pd10_vcodec_engine *eng,
	const uint8_t *y_p, const uint8_t *u_p, const uint8_t *v_p,
	uint32_t y_stride, uint32_t u_stride, uint32_t v_stride,
	uint32_t sw, uint32_t sh,
	uint16_t *dst, uint32_t dst_stride_px,
	uint32_t dw, uint32_t dh)
{
	if (!y_p || !u_p || !v_p || !dst || !sw || !sh || !dw || !dh) return -EINVAL;
	uint32_t swe = sw & ~1U, she = sh & ~1U;
	uint32_t dwe = dw & ~1U, dhe = dh & ~1U;
	if (eng && eng->hw_mdp && eng->fd >= 0 &&
	    swe >= 16U && swe <= 1920U && she >= 16U && she <= 1088U &&
	    dwe >= 16U && dwe <= 1920U && dhe >= 16U && dhe <= 1088U) {
		uint32_t y_bytes = swe * she;
		uint32_t uv_bytes = y_bytes / 4U;
		uint32_t src_bytes = y_bytes + uv_bytes * 2U;
		uint32_t dst_bytes = dwe * dhe * 2U;
		if (pd10_vc_buf_ensure(eng->fd, &eng->src, src_bytes) == 0 &&
		    pd10_vc_buf_ensure(eng->fd, &eng->dst, dst_bytes) == 0) {
			uint8_t *sb = (uint8_t *)eng->src.map;
			uint8_t *ub = sb + y_bytes;
			uint8_t *vb = ub + uv_bytes;
			if (y_stride == swe) {
				memcpy(sb, y_p, y_bytes);
			} else {
				for (uint32_t r = 0; r < she; r++)
					memcpy(sb + (size_t)r * swe, y_p + (size_t)r * y_stride, swe);
			}
			uint32_t cw = swe / 2U, ch = she / 2U;
			if (u_stride == cw && v_stride == cw) {
				memcpy(ub, u_p, uv_bytes);
				memcpy(vb, v_p, uv_bytes);
			} else {
				for (uint32_t r = 0; r < ch; r++) {
					memcpy(ub + (size_t)r * cw, u_p + (size_t)r * u_stride, cw);
					memcpy(vb + (size_t)r * cw, v_p + (size_t)r * v_stride, cw);
				}
			}
			struct pd10_vcodec_mdp_req req;
			memset(&req, 0, sizeof(req));
			req.src_handle = eng->src.handle;
			req.dst_handle = eng->dst.handle;
			req.src_fmt = PD10_VCODEC_FMT_I420;
			req.dst_fmt = PD10_VCODEC_FMT_RGB565;
			req.src_w = swe;
			req.src_h = she;
			req.src_stride = swe;
			req.u_offset = y_bytes;
			req.v_offset = y_bytes + uv_bytes;
			req.dst_w = dwe;
			req.dst_h = dhe;
			req.timeout_ms = 250U;
			if (ioctl(eng->fd, PD10_VCODEC_IOCTL_MDP_BLIT, &req) == 0) {
				const uint16_t *db = (const uint16_t *)eng->dst.map;
				if (dst_stride_px == dwe) {
					memcpy(dst, db, dst_bytes);
				} else {
					for (uint32_t r = 0; r < dhe; r++)
						memcpy(dst + (size_t)r * dst_stride_px,
						       db + (size_t)r * dwe, (size_t)dwe * 2U);
				}
				return 1;
			}
		}
	}
	pd10_vc_cpu_i420_to_rgb565(y_p, u_p, v_p, y_stride, u_stride, v_stride,
				   sw, sh, dst, dst_stride_px, dw, dh);
	return 0;
}

/* Shared mmap frame writer for /run/pd10/media-frame.raw (PD56 seq-lock). */
struct pd10_media_frame_writer {
	int fd;
	void *map;
	uint32_t seq;
	uint32_t last_x0, last_y0, last_dw, last_dh;
};

static inline int pd10_media_frame_writer_open(struct pd10_media_frame_writer *w, const char *path)
{
	if (!w || !path || !path[0]) return -EINVAL;
	memset(w, 0, sizeof(*w));
	w->fd = -1;
#ifdef O_CLOEXEC
	int fd = open(path, O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0644);
#else
	int fd = open(path, O_RDWR | O_CREAT | O_NOFOLLOW, 0644);
	if (fd >= 0) (void)fcntl(fd, F_SETFD, FD_CLOEXEC);
#endif
	if (fd < 0) return -errno;
	struct stat st;
	if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
		close(fd);
		return -EINVAL;
	}
	if (ftruncate(fd, (off_t)PD10_MEDIA_FRAME_BYTES) != 0) {
		int err = -errno;
		close(fd);
		return err;
	}
	void *m = mmap(NULL, PD10_MEDIA_FRAME_BYTES, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (m == MAP_FAILED) {
		int err = -errno;
		close(fd);
		return err;
	}
	w->fd = fd;
	w->map = m;
	struct pd10_media_frame_hdr *hdr = (struct pd10_media_frame_hdr *)m;
	if (hdr->magic == PD10_MEDIA_FRAME_MAGIC)
		w->seq = (hdr->seq + 2U) & ~1U;
	else
		memset(m, 0, PD10_MEDIA_FRAME_BYTES);
	/* A new stream publishes its own first frame before the reader can reuse this mmap. */
	hdr->seq = w->seq | 1U;
	__sync_synchronize();
	hdr->magic = PD10_MEDIA_FRAME_MAGIC;
	hdr->width = PD10_MEDIA_FRAME_W;
	hdr->height = PD10_MEDIA_FRAME_H;
	return 0;
}

static inline void pd10_media_frame_writer_close(struct pd10_media_frame_writer *w)
{
	if (!w) return;
	if (w->map) {
		munmap(w->map, PD10_MEDIA_FRAME_BYTES);
		w->map = NULL;
	}
	if (w->fd >= 0) {
		close(w->fd);
		w->fd = -1;
	}
}

/* Publish an I420 frame directly into the shared 1024x600 RGB565 frame buffer
 * using hardware MDP scaling + letterbox, protected by seq-lock. */
static inline int pd10_media_frame_publish_i420(
	struct pd10_media_frame_writer *w,
	struct pd10_vcodec_engine *eng,
	const uint8_t *y_p, const uint8_t *u_p, const uint8_t *v_p,
	uint32_t y_stride, uint32_t u_stride, uint32_t v_stride,
	uint32_t sw, uint32_t sh, uint32_t extra_flags)
{
	if (!w || !w->map) return -EINVAL;
	struct pd10_media_frame_hdr *hdr = (struct pd10_media_frame_hdr *)w->map;
	uint16_t *pix = (uint16_t *)((uint8_t *)w->map + sizeof(*hdr));
	uint32_t dw = 0, dh = 0, x0 = 0, y0 = 0;
	pd10_vc_fit_even(sw, sh, PD10_MEDIA_FRAME_W, PD10_MEDIA_FRAME_H, &dw, &dh, &x0, &y0);

	w->seq += 2U;
	if (w->seq == 0U) w->seq = 2U;
	hdr->seq = w->seq | 1U; /* odd = write in progress */
	__sync_synchronize();

	if (x0 != w->last_x0 || y0 != w->last_y0 || dw != w->last_dw || dh != w->last_dh) {
		memset(pix, 0, (size_t)PD10_MEDIA_FRAME_PIXELS * 2U);
		w->last_x0 = x0;
		w->last_y0 = y0;
		w->last_dw = dw;
		w->last_dh = dh;
	}
	int used_hw = pd10_vcodec_engine_i420_to_rgb565(
		eng, y_p, u_p, v_p, y_stride, u_stride, v_stride, sw, sh,
		pix + (size_t)y0 * PD10_MEDIA_FRAME_W + x0, PD10_MEDIA_FRAME_W, dw, dh);
	if (used_hw < 0) return used_hw;

	hdr->magic = PD10_MEDIA_FRAME_MAGIC;
	hdr->width = PD10_MEDIA_FRAME_W;
	hdr->height = PD10_MEDIA_FRAME_H;
	hdr->x0 = x0;
	hdr->y0 = y0;
	hdr->dw = dw;
	hdr->dh = dh;
	hdr->flags = extra_flags | (used_hw ? PD10_MEDIA_FRAME_FLAG_HW_MDP : 0U);
	__sync_synchronize();
	hdr->seq = w->seq; /* even = complete frame visible to readers */
	return used_hw;
}

#endif /* PD10_VCODEC_ENGINE_H */
