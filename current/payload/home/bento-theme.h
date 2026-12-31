/* SPDX-License-Identifier: GPL-2.0-only */
/* Shared PD10 TabletOS Bento UI visual primitives (Aurora / Day / Night).
 * Optimized scanline-span and perimeter-only primitives (zero O(w*h) borders,
 * zero per-pixel divisions, 32-bit word fills for opaque spans). */
#ifndef NANO_BENTO_THEME_H
#define NANO_BENTO_THEME_H

static inline void bento_span_fill(uint16_t *dst, int count, uint16_t color) {
 if (count <= 0) return;
 if (((uintptr_t)dst & 2U) && count > 0) { *dst++ = color; count--; }
 uint32_t pair = ((uint32_t)color << 16) | (uint32_t)color;
 uint32_t *d32 = (uint32_t *)dst;
 int pairs = count >> 1;
 while (pairs--) *d32++ = pair;
 if (count & 1) *(uint16_t *)d32 = color;
}

static inline void bento_span_blend(uint16_t *dst, int count, uint16_t color, unsigned a) {
 if (count <= 0 || a == 0U) return;
 if (a >= 248U) { bento_span_fill(dst, count, color); return; }
 unsigned b = 255U - a;
 unsigned sr = (color >> 11) * a + 128U;
 unsigned sg = ((color >> 5) & 63U) * a + 128U;
 unsigned sb = (color & 31U) * a + 128U;
 for (int i = 0; i < count; i++) {
  uint16_t d = dst[i];
  unsigned r = sr + (d >> 11) * b;
  unsigned g = sg + ((d >> 5) & 63U) * b;
  unsigned bl = sb + (d & 31U) * b;
  dst[i] = (uint16_t)((((r + (r >> 8)) >> 8) << 11) |
                      (((g + (g >> 8)) >> 8) << 5) |
                      ((bl + (bl >> 8)) >> 8));
 }
}

static inline int bento_in_rr(int px, int py, int w, int h, int r) {
 if (r < 1) return 1;
 if (r * 2 > w) r = w / 2;
 if (r * 2 > h) r = h / 2;
 int cx = px < r ? r - px : px >= w - r ? px - (w - r - 1) : 0;
 int cy = py < r ? r - py : py >= h - r ? py - (h - r - 1) : 0;
 return cx * cx + cy * cy <= r * r;
}

static inline int bento_isqrt(int v) {
 if (v <= 0) return 0;
 int res = 0, bit = 1 << 14;
 while (bit > v) bit >>= 2;
 while (bit != 0) {
  if (v >= res + bit) { v -= res + bit; res = (res >> 1) + bit; }
  else res >>= 1;
  bit >>= 2;
 }
 return res;
}

static inline int bento_clamp_r(int w, int h, int r) {
 if (r < 1) return 0;
 if (r * 2 > w) r = w / 2;
 if (r * 2 > h) r = h / 2;
 return r;
}

/* Exact horizontal inset for row ly in [0, h) of a rounded rect with radius r. */
static inline int bento_rr_inset(int ly, int h, int r) {
 if (r < 1) return 0;
 int cy = ly < r ? r - ly : ly >= h - r ? ly - (h - r - 1) : 0;
 if (cy <= 0) return 0;
 int rem = r * r - cy * cy;
 if (rem <= 0) return r;
 int dx = bento_isqrt(rem);
 return r > dx ? r - dx : 0;
}

static void bento_fill_rr_clip(int x, int y, int w, int h, int r, uint16_t color, unsigned alpha,
                               int cx0, int cy0, int cx1, int cy1) {
 if (alpha == 0 || w <= 0 || h <= 0) return;
#ifdef PD10_GPU_DL_H
 if (gpu_dl_active()) {
  uint32_t col = gpu_dl_argb(color, alpha);
  if (r < 1) gpu_dl_rect_clip(x, y, w, h, col, cx0, cy0, cx1, cy1);
  else gpu_dl_rr_grad_clip(x, y, w, h, bento_clamp_r(w, h, r), col, col, 0U, 0, cx0, cy0, cx1, cy1);
  return;
 }
#endif
 int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
 int x1 = x + w > W ? W : x + w, y1 = y + h > H ? H : y + h;
 if (x0 < cx0) x0 = cx0;
 if (y0 < cy0) y0 = cy0;
 if (x1 > cx1) x1 = cx1;
 if (y1 > cy1) y1 = cy1;
 if (x0 >= x1 || y0 >= y1) return;
 r = bento_clamp_r(w, h, r);
 for (int j = y0; j < y1; j++) {
  int ins = bento_rr_inset(j - y, h, r);
  int sx = x + ins, ex = x + w - ins;
  if (sx < x0) sx = x0;
  if (ex > x1) ex = x1;
  if (sx < ex) bento_span_blend(pixels + j * W + sx, ex - sx, color, alpha);
 }
}

static void bento_fill_rr(int x, int y, int w, int h, int r, uint16_t color, unsigned alpha) {
 bento_fill_rr_clip(x, y, w, h, r, color, alpha, 0, 0, W, H);
}

/* O(w + h) perimeter-only rounded-rectangle border (never scans interior pixels). */
static void bento_stroke_rr_clip(int x, int y, int w, int h, int r, uint16_t color, unsigned alpha,
                                 int cx0, int cy0, int cx1, int cy1) {
 if (alpha == 0 || w <= 0 || h <= 0) return;
#ifdef PD10_GPU_DL_H
 if (gpu_dl_active()) {
  gpu_dl_rr_grad_clip(x, y, w, h, bento_clamp_r(w, h, r), 0U, 0U,
                      gpu_dl_argb(color, alpha), 15, cx0, cy0, cx1, cy1);
  return;
 }
#endif
 int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
 int x1 = x + w > W ? W : x + w, y1 = y + h > H ? H : y + h;
 if (x0 < cx0) x0 = cx0;
 if (y0 < cy0) y0 = cy0;
 if (x1 > cx1) x1 = cx1;
 if (y1 > cy1) y1 = cy1;
 if (x0 >= x1 || y0 >= y1) return;
 r = bento_clamp_r(w, h, r);
 int ir = r > 1 ? bento_clamp_r(w - 2, h - 2, r - 1) : 0;
 for (int j = y0; j < y1; j++) {
  int ly = j - y;
  uint16_t *row = pixels + j * W;
  if (ly == 0 || ly == h - 1) {
   int ins = bento_rr_inset(ly, h, r);
   int sx = x + ins, ex = x + w - ins;
   if (sx < x0) sx = x0;
   if (ex > x1) ex = x1;
   if (sx < ex) bento_span_blend(row + sx, ex - sx, color, alpha);
  } else if (ly >= r && ly < h - r) {
   if (x >= x0 && x < x1) row[x] = blend565(color, row[x], alpha);
   int rx = x + w - 1;
   if (rx > x && rx >= x0 && rx < x1) row[rx] = blend565(color, row[rx], alpha);
  } else {
   int o_ins = bento_rr_inset(ly, h, r);
   int i_ins = 1 + bento_rr_inset(ly - 1, h - 2, ir);
   if (i_ins <= o_ins) i_ins = o_ins + 1;
   int ls = x + o_ins, le = x + i_ins;
   int rs = x + w - i_ins, re = x + w - o_ins;
   if (le > rs) {
    int sx = ls < x0 ? x0 : ls, ex = re > x1 ? x1 : re;
    if (sx < ex) bento_span_blend(row + sx, ex - sx, color, alpha);
   } else {
    if (ls < x0) ls = x0;
    if (le > x1) le = x1;
    if (ls < le) bento_span_blend(row + ls, le - ls, color, alpha);
    if (rs < x0) rs = x0;
    if (re > x1) re = x1;
    if (rs < re) bento_span_blend(row + rs, re - rs, color, alpha);
   }
  }
 }
}

static void bento_stroke_rr(int x, int y, int w, int h, int r, uint16_t color, unsigned alpha) {
 bento_stroke_rr_clip(x, y, w, h, r, color, alpha, 0, 0, W, H);
}

static void bento_glass(int x, int y, int w, int h, int r,
                        uint16_t fill, unsigned fill_a,
                        uint16_t border, unsigned border_a) {
#ifdef PD10_GPU_DL_H
 if (gpu_dl_active()) {
  uint32_t fc = gpu_dl_argb(fill, fill_a);
  uint32_t bc = gpu_dl_argb(border, border_a);
  gpu_dl_rr_grad_clip(x, y, w, h, bento_clamp_r(w, h, r), fc, fc, bc, border_a ? 15 : 0, 0, 0, W, H);
  return;
 }
#endif
 bento_fill_rr(x, y, w, h, r, fill, fill_a);
 bento_stroke_rr(x, y, w, h, r, border, border_a);
}

static void bento_hline(int x, int y, int w, uint16_t color, unsigned alpha) {
 if (y < 0 || y >= H || w <= 0 || alpha == 0) return;
#ifdef PD10_GPU_DL_H
 if (gpu_dl_active()) { gpu_dl_rect(x, y, w, 1, gpu_dl_argb(color, alpha)); return; }
#endif
 int x0 = x < 0 ? 0 : x, x1 = x + w > W ? W : x + w;
 if (x0 < x1) bento_span_blend(pixels + y * W + x0, x1 - x0, color, alpha);
}

static void bento_hline_clip(int x, int y, int w, uint16_t color, unsigned alpha,
                             int cx0, int cy0, int cx1, int cy1) {
 if (y < 0 || y >= H || y < cy0 || y >= cy1 || w <= 0 || alpha == 0) return;
#ifdef PD10_GPU_DL_H
 if (gpu_dl_active()) { gpu_dl_rect_clip(x, y, w, 1, gpu_dl_argb(color, alpha), cx0, cy0, cx1, cy1); return; }
#endif
 int x0 = x < 0 ? 0 : x, x1 = x + w > W ? W : x + w;
 if (x0 < cx0) x0 = cx0;
 if (x1 > cx1) x1 = cx1;
 if (x0 < x1) bento_span_blend(pixels + y * W + x0, x1 - x0, color, alpha);
}

static void bento_dot_clip(int cx, int cy, int r, uint16_t color, unsigned alpha,
                           int cx0, int cy0, int cx1, int cy1) {
 if (r < 0 || alpha == 0) return;
#ifdef PD10_GPU_DL_H
 if (gpu_dl_active()) {
  int d = r * 2 + 1;
  uint32_t col = gpu_dl_argb(color, alpha);
  if (r == 0) gpu_dl_rect_clip(cx, cy, 1, 1, col, cx0, cy0, cx1, cy1);
  else gpu_dl_rr_grad_clip(cx - r, cy - r, d, d, r + 1, col, col, 0U, 0, cx0, cy0, cx1, cy1);
  return;
 }
#endif
 int y0 = cy - r, y1 = cy + r;
 if (y0 < 0) y0 = 0; if (y0 < cy0) y0 = cy0;
 if (y1 >= H) y1 = H - 1; if (y1 >= cy1) y1 = cy1 - 1;
 int rr = r * r;
 for (int j = y0; j <= y1; j++) {
  int dy = j - cy;
  int dx = bento_isqrt(rr - dy * dy);
  int sx = cx - dx, ex = cx + dx + 1;
  if (sx < 0) sx = 0; if (sx < cx0) sx = cx0;
  if (ex > W) ex = W; if (ex > cx1) ex = cx1;
  if (sx < ex) bento_span_blend(pixels + j * W + sx, ex - sx, color, alpha);
 }
}

static void bento_dot(int cx, int cy, int r, uint16_t color) {
 bento_dot_clip(cx, cy, r, color, 255U, 0, 0, W, H);
}

static void bento_glass_clip(int x, int y, int w, int h, int r,
                             uint16_t fill, unsigned fill_a,
                             uint16_t border, unsigned border_a,
                             int cx0, int cy0, int cx1, int cy1) {
#ifdef PD10_GPU_DL_H
 if (gpu_dl_active()) {
  uint32_t fc = gpu_dl_argb(fill, fill_a);
  uint32_t bc = gpu_dl_argb(border, border_a);
  gpu_dl_rr_grad_clip(x, y, w, h, bento_clamp_r(w, h, r), fc, fc, bc, border_a ? 15 : 0, cx0, cy0, cx1, cy1);
  return;
 }
#endif
 bento_fill_rr_clip(x, y, w, h, r, fill, fill_a, cx0, cy0, cx1, cy1);
 bento_stroke_rr_clip(x, y, w, h, r, border, border_a, cx0, cy0, cx1, cy1);
}

static void bento_fill_rr_grad(int x, int y, int w, int h, int r,
                               uint16_t top_col, uint16_t bot_col, unsigned alpha) {
 if (h <= 0 || w <= 0 || alpha == 0) return;
#ifdef PD10_GPU_DL_H
 if (gpu_dl_active()) {
  gpu_dl_rr_grad_clip(x, y, w, h, bento_clamp_r(w, h, r),
                      gpu_dl_argb(top_col, alpha), gpu_dl_argb(bot_col, alpha),
                      0U, 0, 0, 0, W, H);
  return;
 }
#endif
 int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
 int x1 = x + w > W ? W : x + w, y1 = y + h > H ? H : y + h;
 if (x0 >= x1 || y0 >= y1) return;
 r = bento_clamp_r(w, h, r);
 int den = h > 1 ? h - 1 : 1;
 for (int j = y0; j < y1; j++) {
  unsigned t = (unsigned)((j - y) * 255 / den);
  uint16_t row_c = blend565(bot_col, top_col, t);
  int ins = bento_rr_inset(j - y, h, r);
  int sx = x + ins, ex = x + w - ins;
  if (sx < x0) sx = x0;
  if (ex > x1) ex = x1;
  if (sx < ex) bento_span_blend(pixels + j * W + sx, ex - sx, row_c, alpha);
 }
}

/* Rim-only drop shadow: never blends interior pixels covered by the card above. */
static void bento_shadow_rr(int x, int y, int w, int h, int r, int spread, unsigned alpha) {
 if (spread <= 0 || alpha == 0 || w <= 0 || h <= 0) return;
#ifdef PD10_GPU_DL_H
 if (gpu_dl_active()) {
  gpu_dl_shadow(x, y, w, h, bento_clamp_r(w, h, r), spread > 4 ? spread : 4, (alpha << 24));
  return;
 }
#endif
 int rim = spread > 4 ? spread : 4;
 int rr = bento_clamp_r(w, h, r);
 /* Bottom exposed strip (y + h .. y + h + rim) */
 for (int dy = 0; dy < rim; dy++) {
  int py = y + h + dy;
  if (py < 0 || py >= H) continue;
  unsigned a = (alpha * (unsigned)(rim - dy)) / (unsigned)(rim + 1);
  if (a < 6U) continue;
  int ins = (rr > 2 ? rr / 2 : 0) + dy;
  int sx = x + ins, ex = x + w - ins + 2;
  if (sx < 0) sx = 0; if (ex > W) ex = W;
  if (sx < ex) bento_span_blend(pixels + py * W + sx, ex - sx, 0, a);
 }
 /* Right exposed edge (x + w .. x + w + 2) */
 int rx0 = x + w, rx1 = x + w + 2;
 if (rx0 < W && rx1 > 0) {
  if (rx0 < 0) rx0 = 0;
  if (rx1 > W) rx1 = W;
  int sy = y + rr, ey = y + h;
  if (sy < 0) sy = 0; if (ey > H) ey = H;
  for (int py = sy; py < ey; py++)
   bento_span_blend(pixels + py * W + rx0, rx1 - rx0, 0, alpha / 2U);
 }
}

static void bento_glass_elevated(int x, int y, int w, int h, int r,
                                 uint16_t top_fill, uint16_t bot_fill, unsigned fill_a,
                                 uint16_t border, unsigned border_a,
                                 uint16_t hi_col, unsigned hi_a) {
#ifdef PD10_GPU_DL_H
 if (gpu_dl_active()) {
  int cr = bento_clamp_r(w, h, r);
  gpu_dl_shadow(x, y, w, h, cr, 4, (42U << 24));
  gpu_dl_rr_grad_clip(x, y, w, h, cr,
                      gpu_dl_argb(top_fill, fill_a), gpu_dl_argb(bot_fill, fill_a),
                      gpu_dl_argb(border, border_a), border_a ? 15 : 0, 0, 0, W, H);
  if (w > r * 2 && hi_a > 0)
   gpu_dl_rect(x + r, y + 1, w - r * 2, 1, gpu_dl_argb(hi_col, hi_a));
  return;
 }
#endif
 bento_shadow_rr(x, y, w, h, r, 4, 42U);
 bento_fill_rr_grad(x, y, w, h, r, top_fill, bot_fill, fill_a);
 bento_stroke_rr(x, y, w, h, r, border, border_a);
 if (w > r * 2 && hi_a > 0)
  bento_hline(x + r, y + 1, w - r * 2, hi_col, hi_a);
}

/* Integer ease-out step toward target (no floating point / libm needed). */
static int bento_ease_out(int cur, int target, int speed_pct) {
 int diff = target - cur;
 if (diff == 0) return target;
 if (diff > -3 && diff < 3) return target;
 int step = (diff * speed_pct) / 100;
 if (step == 0) step = diff > 0 ? 1 : -1;
 return cur + step;
}

static void bento_draw_weather_icon(int cx, int cy, int code, int day,
                                    int cx0, int cy0, int cx1, int cy1) {
 uint16_t sun = day ? rgb(245, 158, 11) : rgb(251, 191, 36);
 uint16_t sun_core = rgb(254, 240, 138);
 uint16_t cloud = day ? rgb(226, 232, 240) : rgb(203, 213, 225);
 uint16_t cloud_dark = day ? rgb(148, 163, 184) : rgb(100, 116, 139);
 uint16_t rain = rgb(56, 189, 248);
 if (code <= 1) {
  bento_dot_clip(cx, cy, 10, sun, 90U, cx0, cy0, cx1, cy1);
  bento_dot_clip(cx, cy, 7, sun, 255U, cx0, cy0, cx1, cy1);
  bento_dot_clip(cx - 2, cy - 2, 3, sun_core, 190U, cx0, cy0, cx1, cy1);
 } else if (code <= 3) {
  bento_dot_clip(cx - 4, cy - 4, 6, sun, 240U, cx0, cy0, cx1, cy1);
  bento_dot_clip(cx + 1, cy + 1, 6, cloud_dark, 220U, cx0, cy0, cx1, cy1);
  bento_dot_clip(cx - 5, cy + 3, 5, cloud, 245U, cx0, cy0, cx1, cy1);
  bento_dot_clip(cx + 5, cy + 3, 5, cloud, 245U, cx0, cy0, cx1, cy1);
  bento_fill_rr_clip(cx - 8, cy + 1, 17, 7, 3, cloud, 250U, cx0, cy0, cx1, cy1);
 } else if (code >= 51 && code <= 99) {
  bento_dot_clip(cx, cy - 2, 6, cloud_dark, 245U, cx0, cy0, cx1, cy1);
  bento_dot_clip(cx - 6, cy + 1, 5, cloud, 245U, cx0, cy0, cx1, cy1);
  bento_dot_clip(cx + 6, cy + 1, 5, cloud, 245U, cx0, cy0, cx1, cy1);
  bento_fill_rr_clip(cx - 9, cy - 1, 19, 7, 3, cloud, 250U, cx0, cy0, cx1, cy1);
  bento_dot_clip(cx - 5, cy + 9, 2, rain, 255U, cx0, cy0, cx1, cy1);
  bento_dot_clip(cx, cy + 11, 2, rain, 255U, cx0, cy0, cx1, cy1);
  bento_dot_clip(cx + 5, cy + 9, 2, rain, 255U, cx0, cy0, cx1, cy1);
 } else {
  bento_dot_clip(cx - 4, cy + 1, 6, cloud_dark, 235U, cx0, cy0, cx1, cy1);
  bento_dot_clip(cx + 4, cy + 2, 5, cloud, 235U, cx0, cy0, cx1, cy1);
  bento_fill_rr_clip(cx - 9, cy, 18, 7, 3, cloud, 240U, cx0, cy0, cx1, cy1);
 }
}

/* Unified Bento mesh background for all sub-screens (Music/Spotify, Wi-Fi,
 * Alarm, Clock, OTA, SMB, SGX, Photo/Audio settings).
 * Cached once in RAM to eliminate 614k/frame software divisions on MT6575. */
static uint16_t bento_sub_bg_cache[W * H];
static int bento_sub_bg_ready;
static void bento_sub_bg(void) {
#ifdef PD10_GPU_DL_H
 if (gpu_dl_active()) {
  gpu_dl_bg_mesh(0);
  gpu_dl_rect(0, 0, W, 76, gpu_dl_argb(rgb(9, 14, 26), 178U));
  gpu_dl_rect(0, 76, W, 1, gpu_dl_argb(rgb(148, 163, 184), 48U));
  return;
 }
#endif
 if (!bento_sub_bg_ready) {
  for (int y = 0; y < H; y++) {
   for (int x = 0; x < W; x++) {
    int d1 = (x - 210) * (x - 210) + (y - 110) * (y - 110);
    int d2 = (x - 810) * (x - 810) + (y - 190) * (y - 190);
    int d3 = (x - 520) * (x - 520) + (y - 510) * (y - 510);
    int g1 = 92 - d1 / 2900; if (g1 < 0) g1 = 0;
    int g2 = 105 - d2 / 3100; if (g2 < 0) g2 = 0;
    int g3 = 72 - d3 / 3600; if (g3 < 0) g3 = 0;
    unsigned r = 10U + (unsigned)(g2 * 2 / 3) + (unsigned)(y * 8 / H);
    unsigned g = 17U + (unsigned)(g1 * 3 / 4) + (unsigned)(g3 / 2);
    unsigned b = 34U + (unsigned)g1 + (unsigned)g2 + (unsigned)(g3 * 2 / 3);
    if (r > 255) r = 255;
    if (g > 255) g = 255;
    if (b > 255) b = 255;
    bento_sub_bg_cache[y * W + x] = rgb(r, g, b);
   }
  }
  bento_sub_bg_ready = 1;
 }
 memcpy(pixels, bento_sub_bg_cache, sizeof bento_sub_bg_cache);
 bento_fill_rr(0, 0, W, 76, 0, rgb(9, 14, 26), 178U);
 bento_hline(0, 76, W, rgb(148, 163, 184), 48U);
}

#endif
