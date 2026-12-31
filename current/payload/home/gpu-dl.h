/* SPDX-License-Identifier: GPL-2.0-only */
/* Pure GPU Display List for PD10 Nano Home (SGX531 Mesa GLES2).
 * When active, Nano Home emits compact draw commands into shared memory instead
 * of rasterizing UI pixels on the CPU; sgx_compositor executes them on SGX531
 * and scans out via PRIME DMA-BUF -> DRM KMS. */
#ifndef PD10_GPU_DL_H
#define PD10_GPU_DL_H

#include <stdint.h>
#include <stddef.h>
#include <string.h>

#define GPU_DL_MAX_CMDS 4096U
#define GPU_DL_TEXT_CAP 16384U
#define GPU_IMG_SLOTS   9

enum gpu_img_slot {
 GPU_IMG_PHOTO       = 0,
 GPU_IMG_HA_CAM      = 1,
 GPU_IMG_MUSIC_COVER = 2,
 GPU_IMG_YT_HERO     = 3,
 GPU_IMG_YT_CARD0    = 4,
 GPU_IMG_YT_CARD1    = 5,
 GPU_IMG_YT_CARD2    = 6,
 GPU_IMG_YT_CARD3    = 7,
 GPU_IMG_SGX_PREVIEW = 8,
};

enum gpu_cmd_type {
 GPU_CMD_NONE    = 0,
 GPU_CMD_BG_MESH = 1, /* x=mode(0=Aurora,1=Day,2=Night,3=Cinema,4=PhotoFallback) */
 GPU_CMD_RECT    = 2,
 GPU_CMD_RR_GRAD = 3, /* fill/grad/stroke/glass/circle via quadratic SDF */
 GPU_CMD_SHADOW  = 4,
 GPU_CMD_LINE    = 5, /* (x,y)->(w,h) */
 GPU_CMD_TEXT    = 6, /* UTF-8 string in dl->text[text_off..+text_len], p0=scale */
 GPU_CMD_IMAGE   = 7, /* p0=slot, r=corner_r, c0=tint_argb */
 GPU_CMD_BLUR    = 8, /* 9-tap frosted-glass blur panel: p0=bg slot, r=radius, c0=tint, c1=rim */
};

#define GPU_CMD_FLAG_CLIP 1U

struct gpu_cmd {
 uint8_t type;
 uint8_t flags;
 int16_t x, y, w, h;
 int16_t cx0, cy0, cx1, cy1;
 int16_t r, p0;
 uint32_t c0, c1, c2;
 uint32_t text_off;
 uint16_t text_len;
 uint16_t pad;
};

struct gpu_dl {
 uint32_t count;
 uint32_t text_used;
 uint32_t dropped;
 struct gpu_cmd cmds[GPU_DL_MAX_CMDS];
 char text[GPU_DL_TEXT_CAP];
};

struct gpu_img_meta {
 uint32_t gen;
 uint16_t w;
 uint16_t h;
};

/* Active recording target (non-NULL only when GPU-only UI mode is engaged). */
static struct gpu_dl *g_gpu_dl;
static int g_gpu_dl_enabled;
static void (*g_gpu_publish_img_fn)(int slot, int w, int h, const uint16_t *pix, uint32_t gen);

static inline void gpu_dl_publish_image(int slot, int w, int h, const uint16_t *pix, uint32_t gen) {
 if (g_gpu_publish_img_fn) g_gpu_publish_img_fn(slot, w, h, pix, gen);
}

static inline int gpu_dl_active(void) {
 return g_gpu_dl_enabled && g_gpu_dl != NULL;
}

static inline uint32_t gpu_dl_argb(uint16_t c565, unsigned alpha) {
 unsigned r = (c565 >> 11) & 31U;
 unsigned g = (c565 >> 5) & 63U;
 unsigned b = c565 & 31U;
 if (alpha > 255U) alpha = 255U;
 return (alpha << 24) | (((r * 255U) / 31U) << 16) | (((g * 255U) / 63U) << 8) | ((b * 255U) / 31U);
}

static inline int16_t gpu_dl_i16(int v) {
 if (v < -32767) return -32767;
 if (v > 32767) return 32767;
 return (int16_t)v;
}

static inline void gpu_dl_begin(struct gpu_dl *dl) {
 g_gpu_dl = dl;
 if (dl) {
  dl->count = 0U;
  dl->text_used = 0U;
  dl->dropped = 0U;
 }
}

static inline void gpu_dl_end(void) {
 g_gpu_dl = NULL;
}

static inline void gpu_dl_copy(struct gpu_dl *dst, const struct gpu_dl *src) {
 if (!dst || !src) return;
 dst->count = src->count <= GPU_DL_MAX_CMDS ? src->count : GPU_DL_MAX_CMDS;
 dst->text_used = src->text_used <= GPU_DL_TEXT_CAP ? src->text_used : GPU_DL_TEXT_CAP;
 dst->dropped = src->dropped;
 if (dst->count) memcpy(dst->cmds, src->cmds, dst->count * sizeof(dst->cmds[0]));
 if (dst->text_used) memcpy(dst->text, src->text, dst->text_used);
}

static inline struct gpu_cmd *gpu_dl_push(uint8_t type) {
 if (!g_gpu_dl) return NULL;
 if (g_gpu_dl->count >= GPU_DL_MAX_CMDS) {
  g_gpu_dl->dropped++;
  return NULL;
 }
 struct gpu_cmd *c = &g_gpu_dl->cmds[g_gpu_dl->count++];
 memset(c, 0, sizeof(*c));
 c->type = type;
 return c;
}

static inline void gpu_dl_set_clip(struct gpu_cmd *c, int cx0, int cy0, int cx1, int cy1) {
 if (!c) return;
 if (cx0 <= 0 && cy0 <= 0 && cx1 >= 1024 && cy1 >= 600) return;
 c->flags |= GPU_CMD_FLAG_CLIP;
 c->cx0 = gpu_dl_i16(cx0);
 c->cy0 = gpu_dl_i16(cy0);
 c->cx1 = gpu_dl_i16(cx1);
 c->cy1 = gpu_dl_i16(cy1);
}

static inline void gpu_dl_bg_mesh(int mode) {
 struct gpu_cmd *c = gpu_dl_push(GPU_CMD_BG_MESH);
 if (!c) return;
 c->x = 0; c->y = 0; c->w = 1024; c->h = 600;
 c->p0 = gpu_dl_i16(mode);
}

static inline void gpu_dl_bg_box(int mode, int x, int y, int w, int h, int r) {
 if (w <= 0 || h <= 0) return;
 struct gpu_cmd *c = gpu_dl_push(GPU_CMD_BG_MESH);
 if (!c) return;
 c->x = gpu_dl_i16(x); c->y = gpu_dl_i16(y);
 c->w = gpu_dl_i16(w); c->h = gpu_dl_i16(h);
 c->r = gpu_dl_i16(r);
 c->p0 = gpu_dl_i16(mode);
}

static inline void gpu_dl_rect_clip(int x, int y, int w, int h, uint32_t argb,
                                    int cx0, int cy0, int cx1, int cy1) {
 if (w <= 0 || h <= 0 || !(argb >> 24)) return;
 struct gpu_cmd *c = gpu_dl_push(GPU_CMD_RECT);
 if (!c) return;
 c->x = gpu_dl_i16(x); c->y = gpu_dl_i16(y);
 c->w = gpu_dl_i16(w); c->h = gpu_dl_i16(h);
 c->c0 = argb;
 gpu_dl_set_clip(c, cx0, cy0, cx1, cy1);
}

static inline void gpu_dl_rect(int x, int y, int w, int h, uint32_t argb) {
 gpu_dl_rect_clip(x, y, w, h, argb, 0, 0, 1024, 600);
}

static inline void gpu_dl_rr_grad_clip(int x, int y, int w, int h, int r,
                                       uint32_t top_argb, uint32_t bot_argb,
                                       uint32_t brd_argb, int brd_px10,
                                       int cx0, int cy0, int cx1, int cy1) {
 if (w <= 0 || h <= 0) return;
 if (!(top_argb >> 24) && !(bot_argb >> 24) && !(brd_argb >> 24)) return;
 struct gpu_cmd *c = gpu_dl_push(GPU_CMD_RR_GRAD);
 if (!c) return;
 c->x = gpu_dl_i16(x); c->y = gpu_dl_i16(y);
 c->w = gpu_dl_i16(w); c->h = gpu_dl_i16(h);
 c->r = gpu_dl_i16(r);
 c->p0 = gpu_dl_i16(brd_px10);
 c->c0 = top_argb;
 c->c1 = bot_argb;
 c->c2 = brd_argb;
 gpu_dl_set_clip(c, cx0, cy0, cx1, cy1);
}

static inline void gpu_dl_shadow(int x, int y, int w, int h, int r, int spread, uint32_t argb) {
 if (w <= 0 || h <= 0 || spread <= 0 || !(argb >> 24)) return;
 struct gpu_cmd *c = gpu_dl_push(GPU_CMD_SHADOW);
 if (!c) return;
 c->x = gpu_dl_i16(x); c->y = gpu_dl_i16(y);
 c->w = gpu_dl_i16(w); c->h = gpu_dl_i16(h);
 c->r = gpu_dl_i16(r);
 c->p0 = gpu_dl_i16(spread);
 c->c0 = argb;
}

static inline void gpu_dl_line_clip(int x0, int y0, int x1, int y1, uint32_t argb,
                                    int cx0, int cy0, int cx1, int cy1) {
 if (!(argb >> 24)) return;
 struct gpu_cmd *c = gpu_dl_push(GPU_CMD_LINE);
 if (!c) return;
 c->x = gpu_dl_i16(x0); c->y = gpu_dl_i16(y0);
 c->w = gpu_dl_i16(x1); c->h = gpu_dl_i16(y1);
 c->c0 = argb;
 gpu_dl_set_clip(c, cx0, cy0, cx1, cy1);
}

static inline void gpu_dl_text_clip(int x, int y, const char *s, int scale, uint32_t argb,
                                    int cx0, int cy0, int cx1, int cy1) {
 if (!g_gpu_dl || !s || !*s || scale < 1 || !(argb >> 24)) return;
 size_t len = strlen(s);
 if (len > 511U) len = 511U;
 if (g_gpu_dl->text_used + len > GPU_DL_TEXT_CAP) {
  g_gpu_dl->dropped++;
  return;
 }
 struct gpu_cmd *c = gpu_dl_push(GPU_CMD_TEXT);
 if (!c) return;
 c->x = gpu_dl_i16(x); c->y = gpu_dl_i16(y);
 c->p0 = gpu_dl_i16(scale);
 c->c0 = argb;
 c->text_off = g_gpu_dl->text_used;
 c->text_len = (uint16_t)len;
 memcpy(g_gpu_dl->text + g_gpu_dl->text_used, s, len);
 g_gpu_dl->text_used += (uint32_t)len;
 gpu_dl_set_clip(c, cx0, cy0, cx1, cy1);
}

static inline void gpu_dl_image_clip(int slot, int x, int y, int w, int h, int r,
                                     uint32_t tint_argb,
                                     int cx0, int cy0, int cx1, int cy1) {
 if (slot < 0 || slot >= GPU_IMG_SLOTS || w <= 0 || h <= 0) return;
 struct gpu_cmd *c = gpu_dl_push(GPU_CMD_IMAGE);
 if (!c) return;
 c->x = gpu_dl_i16(x); c->y = gpu_dl_i16(y);
 c->w = gpu_dl_i16(w); c->h = gpu_dl_i16(h);
 c->r = gpu_dl_i16(r);
 c->p0 = gpu_dl_i16(slot);
 c->c0 = tint_argb;
 gpu_dl_set_clip(c, cx0, cy0, cx1, cy1);
}

static inline void gpu_dl_blur_panel(int x, int y, int w, int h, int r,
                                     int bg_slot, uint32_t tint_argb, uint32_t rim_argb) {
 if (w <= 0 || h <= 0) return;
 struct gpu_cmd *c = gpu_dl_push(GPU_CMD_BLUR);
 if (!c) return;
 c->x = gpu_dl_i16(x); c->y = gpu_dl_i16(y);
 c->w = gpu_dl_i16(w); c->h = gpu_dl_i16(h);
 c->r = gpu_dl_i16(r);
 c->p0 = gpu_dl_i16(bg_slot);
 c->c0 = tint_argb;
 c->c1 = rim_argb;
}

#endif
