/* SPDX-License-Identifier: GPL-2.0-only */
/* Fixed-point BT.601 YUV420 (NV12 / I420) to RGB565 scaler for PD10 1024x600 display.
 * Supports Full HD (1920x1080) downscale without heap allocation or floating point. */
#ifndef PD10_YUV_RGB565_H
#define PD10_YUV_RGB565_H

#include <stddef.h>
#include <stdint.h>

static inline uint8_t pd10_yuv_clamp8(int v)
{
	if (v < 0)
		return 0U;
	if (v > 255)
		return 255U;
	return (uint8_t)v;
}

static inline uint16_t pd10_yuv_to_rgb565_px(uint8_t y, uint8_t u, uint8_t v)
{
	int c = (int)y - 16;
	int d = (int)u - 128;
	int e = (int)v - 128;
	int r, g, b;

	if (c < 0)
		c = 0;
	r = (298 * c + 409 * e + 128) >> 8;
	g = (298 * c - 100 * d - 208 * e + 128) >> 8;
	b = (298 * c + 516 * d + 128) >> 8;
	return (uint16_t)((((uint16_t)pd10_yuv_clamp8(r) & 0xf8U) << 8) |
			  (((uint16_t)pd10_yuv_clamp8(g) & 0xfcU) << 3) |
			  ((uint16_t)pd10_yuv_clamp8(b) >> 3));
}

/* Scale NV12 (semi-planar Y + interleaved UV) or I420 (planar Y + U + V) to RGB565.
 * When v_plane == NULL, uv_plane is interpreted as NV12 interleaved (U,V) pairs. */
static inline int pd10_yuv420_to_rgb565_scale(
	const uint8_t *y_plane, const uint8_t *uv_plane, const uint8_t *v_plane,
	uint32_t src_w, uint32_t src_h, uint32_t y_stride, uint32_t uv_stride,
	uint16_t *dst_rgb565, uint32_t dst_w, uint32_t dst_h, uint32_t dst_stride_px)
{
	uint32_t dy, dx;

	if (!y_plane || !uv_plane || !dst_rgb565 || !src_w || !src_h ||
	    !dst_w || !dst_h || y_stride < src_w || dst_stride_px < dst_w)
		return -1;
	if (!v_plane && uv_stride < ((src_w + 1U) & ~1U))
		return -1;
	if (v_plane && uv_stride < ((src_w + 1U) >> 1))
		return -1;

	for (dy = 0; dy < dst_h; dy++) {
		uint32_t sy = (uint32_t)(((uint64_t)dy * (uint64_t)src_h) / (uint64_t)dst_h);
		const uint8_t *y_row = y_plane + (size_t)sy * y_stride;
		const uint8_t *u_row = uv_plane + (size_t)(sy >> 1) * uv_stride;
		const uint8_t *v_row = v_plane ? (v_plane + (size_t)(sy >> 1) * uv_stride) : NULL;
		uint16_t *dst_row = dst_rgb565 + (size_t)dy * dst_stride_px;

		for (dx = 0; dx < dst_w; dx++) {
			uint32_t sx = (uint32_t)(((uint64_t)dx * (uint64_t)src_w) / (uint64_t)dst_w);
			uint8_t yv = y_row[sx];
			uint8_t uv, vv;

			if (v_row) {
				uv = u_row[sx >> 1];
				vv = v_row[sx >> 1];
			} else {
				uint32_t cidx = sx & ~1U;
				uv = u_row[cidx];
				vv = u_row[cidx + 1U];
			}
			dst_row[dx] = pd10_yuv_to_rgb565_px(yv, uv, vv);
		}
	}
	return 0;
}

#endif /* PD10_YUV_RGB565_H */
