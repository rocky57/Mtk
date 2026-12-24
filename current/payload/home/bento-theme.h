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
 int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
 int x1 = x + w > W ? W : x + w, y1 = y + h > H ? H : y + h;
 for (int j = y0; j < y1; j++) {
  for (int i = x0; i < x1; i++) {
   if (bento_in_rr(i - x, j - y, w, h, r))
    pixels[j * W + i] = blend565(color, pixels[j * W + i], alpha);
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

/* Unified Bento mesh background for all sub-screens (Music/Spotify, Wi-Fi,
 * Alarm, Clock, OTA, SMB, SGX, Photo/Audio settings). */
static void bento_sub_bg(void) {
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
   pixels[y * W + x] = rgb(r, g, b);
  }
 }
 bento_fill_rr(0, 0, W, 76, 0, rgb(9, 14, 26), 178U);
 bento_hline(0, 76, W, rgb(148, 163, 184), 48U);
}

#endif
