/* SPDX-License-Identifier: GPL-2.0-only */
/* Shared PD10 TabletOS Bento UI visual primitives (Aurora / Day / Night).
 * Included before wifi-ui.h so every sub-screen shares identical glass style. */
#ifndef NANO_BENTO_THEME_H
#define NANO_BENTO_THEME_H

static int bento_in_rr(int px, int py, int w, int h, int r) {
 if (r < 1) return 1;
 if (r * 2 > w) r = w / 2;
 if (r * 2 > h) r = h / 2;
 int cx = px < r ? r - px : px >= w - r ? px - (w - r - 1) : 0;
 int cy = py < r ? r - py : py >= h - r ? py - (h - r - 1) : 0;
 return cx * cx + cy * cy <= r * r;
}

static void bento_fill_rr(int x, int y, int w, int h, int r, uint16_t color, unsigned alpha) {
 if (alpha == 0 || w <= 0 || h <= 0) return;
 int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
 int x1 = x + w > W ? W : x + w, y1 = y + h > H ? H : y + h;
 if (r < 1) {
  for (int j = y0; j < y1; j++) {
   uint16_t *row = pixels + j * W;
   if (alpha >= 255U) {
    for (int i = x0; i < x1; i++) row[i] = color;
   } else {
    for (int i = x0; i < x1; i++) row[i] = blend565(color, row[i], alpha);
   }
  }
  return;
 }
 for (int j = y0; j < y1; j++) {
  for (int i = x0; i < x1; i++) {
   if (bento_in_rr(i - x, j - y, w, h, r))
    pixels[j * W + i] = alpha >= 255U ? color : blend565(color, pixels[j * W + i], alpha);
  }
 }
}

static void bento_stroke_rr(int x, int y, int w, int h, int r, uint16_t color, unsigned alpha) {
 int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
 int x1 = x + w > W ? W : x + w, y1 = y + h > H ? H : y + h;
 for (int j = y0; j < y1; j++) {
  for (int i = x0; i < x1; i++) {
   int lx = i - x, ly = j - y;
   if (!bento_in_rr(lx, ly, w, h, r)) continue;
   int inner = lx > 0 && ly > 0 && lx < w - 1 && ly < h - 1 &&
               bento_in_rr(lx - 1, ly - 1, w - 2, h - 2, r > 1 ? r - 1 : 0);
   if (!inner)
    pixels[j * W + i] = blend565(color, pixels[j * W + i], alpha);
  }
 }
}

static void bento_glass(int x, int y, int w, int h, int r,
                        uint16_t fill, unsigned fill_a,
                        uint16_t border, unsigned border_a) {
 bento_fill_rr(x, y, w, h, r, fill, fill_a);
 bento_stroke_rr(x, y, w, h, r, border, border_a);
}

static void bento_hline(int x, int y, int w, uint16_t color, unsigned alpha) {
 if (y < 0 || y >= H) return;
 int x0 = x < 0 ? 0 : x, x1 = x + w > W ? W : x + w;
 for (int i = x0; i < x1; i++)
  pixels[y * W + i] = blend565(color, pixels[y * W + i], alpha);
}

static void bento_hline_clip(int x, int y, int w, uint16_t color, unsigned alpha,
                             int cx0, int cy0, int cx1, int cy1) {
 if (y < 0 || y >= H || y < cy0 || y >= cy1) return;
 int x0 = x < 0 ? 0 : x, x1 = x + w > W ? W : x + w;
 if (x0 < cx0) x0 = cx0;
 if (x1 > cx1) x1 = cx1;
 for (int i = x0; i < x1; i++)
  pixels[y * W + i] = blend565(color, pixels[y * W + i], alpha);
}

static void bento_dot(int cx, int cy, int r, uint16_t color) {
 for (int j = cy - r; j <= cy + r; j++) {
  if (j < 0 || j >= H) continue;
  for (int i = cx - r; i <= cx + r; i++) {
   if (i < 0 || i >= W) continue;
   int dx = i - cx, dy = j - cy;
   if (dx * dx + dy * dy <= r * r) pixels[j * W + i] = color;
  }
 }
}

static void bento_dot_clip(int cx, int cy, int r, uint16_t color, unsigned alpha,
                           int cx0, int cy0, int cx1, int cy1) {
 int x0 = cx - r, x1 = cx + r, y0 = cy - r, y1 = cy + r;
 if (x0 < 0) x0 = 0; if (x0 < cx0) x0 = cx0;
 if (y0 < 0) y0 = 0; if (y0 < cy0) y0 = cy0;
 if (x1 >= W) x1 = W - 1; if (x1 >= cx1) x1 = cx1 - 1;
 if (y1 >= H) y1 = H - 1; if (y1 >= cy1) y1 = cy1 - 1;
 for (int j = y0; j <= y1; j++) {
  int dy = j - cy;
  for (int i = x0; i <= x1; i++) {
   int dx = i - cx;
   if (dx * dx + dy * dy <= r * r)
    pixels[j * W + i] = alpha >= 255U ? color : blend565(color, pixels[j * W + i], alpha);
  }
 }
}

static void bento_fill_rr_clip(int x, int y, int w, int h, int r, uint16_t color, unsigned alpha,
                               int cx0, int cy0, int cx1, int cy1) {
 int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
 int x1 = x + w > W ? W : x + w, y1 = y + h > H ? H : y + h;
 if (x0 < cx0) x0 = cx0; if (y0 < cy0) y0 = cy0;
 if (x1 > cx1) x1 = cx1; if (y1 > cy1) y1 = cy1;
 for (int j = y0; j < y1; j++) {
  for (int i = x0; i < x1; i++) {
   if (bento_in_rr(i - x, j - y, w, h, r))
    pixels[j * W + i] = blend565(color, pixels[j * W + i], alpha);
  }
 }
}

static void bento_stroke_rr_clip(int x, int y, int w, int h, int r, uint16_t color, unsigned alpha,
                                 int cx0, int cy0, int cx1, int cy1) {
 int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
 int x1 = x + w > W ? W : x + w, y1 = y + h > H ? H : y + h;
 if (x0 < cx0) x0 = cx0; if (y0 < cy0) y0 = cy0;
 if (x1 > cx1) x1 = cx1; if (y1 > cy1) y1 = cy1;
 for (int j = y0; j < y1; j++) {
  for (int i = x0; i < x1; i++) {
   int lx = i - x, ly = j - y;
   if (!bento_in_rr(lx, ly, w, h, r)) continue;
   int inner = lx > 0 && ly > 0 && lx < w - 1 && ly < h - 1 &&
               bento_in_rr(lx - 1, ly - 1, w - 2, h - 2, r > 1 ? r - 1 : 0);
   if (!inner)
    pixels[j * W + i] = blend565(color, pixels[j * W + i], alpha);
  }
 }
}

static void bento_glass_clip(int x, int y, int w, int h, int r,
                             uint16_t fill, unsigned fill_a,
                             uint16_t border, unsigned border_a,
                             int cx0, int cy0, int cx1, int cy1) {
 bento_fill_rr_clip(x, y, w, h, r, fill, fill_a, cx0, cy0, cx1, cy1);
 bento_stroke_rr_clip(x, y, w, h, r, border, border_a, cx0, cy0, cx1, cy1);
}

static void bento_fill_rr_grad(int x, int y, int w, int h, int r,
                               uint16_t top_col, uint16_t bot_col, unsigned alpha) {
 if (h <= 0 || w <= 0) return;
 int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
 int x1 = x + w > W ? W : x + w, y1 = y + h > H ? H : y + h;
 for (int j = y0; j < y1; j++) {
  unsigned t = (unsigned)((j - y) * 255 / (h > 1 ? h - 1 : 1));
  uint16_t row_c = blend565(bot_col, top_col, t);
  for (int i = x0; i < x1; i++) {
   if (bento_in_rr(i - x, j - y, w, h, r))
    pixels[j * W + i] = blend565(row_c, pixels[j * W + i], alpha);
  }
 }
}

static void bento_shadow_rr(int x, int y, int w, int h, int r, int spread, unsigned alpha) {
 if (spread <= 0 || alpha == 0) return;
 uint16_t black = 0;
 bento_fill_rr(x - spread / 2, y + spread / 2, w + spread, h + spread, r + spread / 2, black, alpha / 2U);
 bento_fill_rr(x, y + 3, w, h + 2, r, black, alpha);
}

static void bento_glass_elevated(int x, int y, int w, int h, int r,
                                 uint16_t top_fill, uint16_t bot_fill, unsigned fill_a,
                                 uint16_t border, unsigned border_a,
                                 uint16_t hi_col, unsigned hi_a) {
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
