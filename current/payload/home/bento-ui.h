/* SPDX-License-Identifier: GPL-2.0-only */
/* PD10 TabletOS Bento UI matching pd10-gpu-ui-mock.html (1024x600).
 * Single source of truth for layout geometry, rendering and hit-testing.
 * Uses only real Nano Home runtime state; zero blocking I/O in UI loop. */
#ifndef NANO_BENTO_UI_H
#define NANO_BENTO_UI_H

/* Top bar & bottom dock */
#define BENTO_TOP_H      44
#define BENTO_TOP_SHADE_H 336
#define BENTO_DOCK_Y     544
#define BENTO_DOCK_H     56
#define BENTO_DOCK_BTN_Y 552
#define BENTO_DOCK_BTN_H 40
#define BENTO_DOCK_BTN_W 158
#define BENTO_DOCK_GAP   8
#define BENTO_DOCK_X0    18

/* Main Bento workspace (y=56..532, px=16, gap=12) */
#define BENTO_PAD        16
#define BENTO_GAP        12
#define BENTO_ROW1_Y     56
#define BENTO_LEFT_X     16
#define BENTO_LEFT_W     404
#define BENTO_HERO_H     350
#define BENTO_HW_Y       (BENTO_ROW1_Y + BENTO_HERO_H + BENTO_GAP) /* 418 */
#define BENTO_HW_H       114

#define BENTO_RIGHT_X    (BENTO_LEFT_X + BENTO_LEFT_W + BENTO_GAP) /* 432 */
#define BENTO_TILE_W     282
#define BENTO_TILE_H     232
#define BENTO_COL2_X     (BENTO_RIGHT_X + BENTO_TILE_W + BENTO_GAP) /* 726 */
#define BENTO_ROW2_Y     (BENTO_ROW1_Y + BENTO_TILE_H + BENTO_GAP) /* 300 */

/* Top-bar clickable pills */
#define BENTO_WIFI_X     252
#define BENTO_WIFI_Y     10
#define BENTO_WIFI_W     244
#define BENTO_WIFI_H     24

/* Hero alarm pill */
#define BENTO_ALARM_X    228
#define BENTO_ALARM_Y    74
#define BENTO_ALARM_W    174
#define BENTO_ALARM_H    24

/* Quick actions 2x2 grid inside bottom-right tile */
#define BENTO_QA_X0      (BENTO_COL2_X + 14)
#define BENTO_QA_Y0      (BENTO_ROW2_Y + 46)
#define BENTO_QA_W       123
#define BENTO_QA_H       78
#define BENTO_QA_GAP     8

static void bento_pill(int x, int y, int w, int h, uint16_t bg, unsigned bg_a,
                       uint16_t brd, unsigned brd_a, const char *label, uint16_t fg) {
 bento_glass(x, y, w, h, h / 2, bg, bg_a, brd, brd_a);
 int tw = text_cols(label) * 10;
 int tx = x + (w - tw) / 2;
 if (tx < x + 6) tx = x + 6;
 text_clip(tx, y + (h - 14) / 2, label, 1, fg, x + 4, y + 1, x + w - 4, y + h - 1);
}

static void bento_action_tile(int x, int y, int w, int h,
                              uint16_t bg, unsigned bg_a, uint16_t brd, unsigned brd_a,
                              const char *title, const char *sub,
                              uint16_t title_fg, uint16_t sub_fg) {
 bento_glass(x, y, w, h, 12, bg, bg_a, brd, brd_a);
 text_clip(x + 10, y + 18, title, 1, title_fg, x + 6, y + 6, x + w - 6, y + 40);
 text_clip(x + 10, y + 42, sub, 1, sub_fg, x + 6, y + 36, x + w - 6, y + h - 8);
}

static void bento_mini_eq(int x, int y, int w, int h, int active, unsigned phase,
                          uint16_t fg_lo, uint16_t fg_hi) {
 const int bars = 20;
 const int gap = 4;
 int bw = (w - gap * (bars - 1)) / bars;
 if (bw < 3) bw = 3;
 bento_fill_rr(x, y, w, h, 8, rgb(8, 16, 28), 255U);
 bento_stroke_rr(x, y, w, h, 8, rgb(148, 163, 184), 48U);
 for (int i = 0; i < bars; i++) {
  unsigned v = active ? (((phase * 7U + (unsigned)i * 19U) % 100U) + 18U) : (18U + (unsigned)((i * 11) % 34));
  if (v > 100U) v = 100U;
  int bh = (int)((unsigned)(h - 10) * v / 100U);
  if (bh < 4) bh = 4;
  int bx = x + i * (bw + gap);
  int by = y + h - 5 - bh;
  bento_fill_rr_grad(bx, by, bw, bh, 2, fg_hi, fg_lo, 240U);
 }
}

static void bento_photo_fallback(int x, int y, int w, int h, int r) {
#ifdef PD10_GPU_DL_H
 if (gpu_dl_active()) {
  gpu_dl_rr_grad_clip(x, y, w, h, r,
                      gpu_dl_argb(rgb(30, 27, 135), 255U),
                      gpu_dl_argb(rgb(175, 72, 75), 255U),
                      0U, 0, x, y, x + w, y + h);
  gpu_dl_rr_grad_clip(x, y + (h * 58 / 100), w, h - (h * 58 / 100), r,
                      gpu_dl_argb(rgb(49, 46, 129), 255U),
                      gpu_dl_argb(rgb(34, 34, 96), 255U),
                      0U, 0, x, y, x + w, y + h);
  gpu_dl_rr_grad_clip(x, y + (h * 72 / 100), w, h - (h * 72 / 100), r,
                      gpu_dl_argb(rgb(22, 24, 58), 255U),
                      gpu_dl_argb(rgb(14, 16, 40), 255U),
                      0U, 0, x, y, x + w, y + h);
  return;
 }
#endif
 for (int j = 0; j < h; j++) {
  int py = y + j;
  if (py < 0 || py >= H) continue;
  for (int i = 0; i < w; i++) {
   int px = x + i;
   if (px < 0 || px >= W || !bento_in_rr(i, j, w, h, r)) continue;
   unsigned rr = 30U + (unsigned)(j * 145 / h);
   unsigned gg = 27U + (unsigned)(j * 45 / h);
   unsigned bb = 75U + (unsigned)((h - j) * 60 / h);
   int ridge = (h * 58 / 100) + ((i * 37 / w) - 18) * ((i * 37 / w) - 18) / 14;
   int ridge2 = (h * 72 / 100) - (i > w / 2 ? (w - i) * 28 / w : i * 28 / w);
   if (j > ridge2) { rr = 22; gg = 24; bb = 58; }
   else if (j > ridge) { rr = 49; gg = 46; bb = 129; }
   pixels[py * W + px] = rgb(rr, gg, bb);
  }
 }
}

static void bento_draw_line(int x0, int y0, int x1, int y1, uint16_t c) {
#ifdef PD10_GPU_DL_H
 if (gpu_dl_active()) { gpu_dl_line_clip(x0, y0, x1, y1, gpu_dl_argb(c, 255U), 0, 0, W, H); return; }
#endif
 int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
 int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
 int err = dx + dy;
 for (;;) {
  if (x0 >= 0 && x0 < W && y0 >= 0 && y0 < H) pixels[y0 * W + x0] = c;
  if (x0 == x1 && y0 == y1) break;
  int e2 = 2 * err;
  if (e2 >= dy) { err += dy; x0 += sx; }
  if (e2 <= dx) { err += dx; y0 += sy; }
 }
}

#ifndef PD10_SGX_LIVE_METRICS
static const char *sgx_live_renderer(void) { return sgx_active ? "SGX531 DPI" : sgx_wall_visible ? "SGX531 BG" : "CPU FB"; }
static int sgx_live_is_mesa(void) { return 0; }
static int sgx_live_gpu_ui(void) { return 0; }
static unsigned sgx_live_gpu_pct(void) { return 0U; }
static unsigned sgx_live_gpu_us(void) { return 0U; }
static unsigned sgx_live_gpu_frames(void) { return 0U; }
#endif

static unsigned bento_cpu_busy_pct(void) {
 static unsigned long long prev_busy, prev_total;
 static uint64_t next_ms;
 static unsigned cached_pct;
 struct timespec ts;
 uint64_t now_ms = 0ULL;
 if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0)
  now_ms = (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000ULL);
 if (next_ms && now_ms < next_ms) return cached_pct;
 next_ms = now_ms + 900ULL;
 FILE *f = fopen("/proc/stat", "r");
 if (!f) return cached_pct;
 unsigned long long u = 0, ni = 0, sys = 0, id = 0, io = 0, irq = 0, sirq = 0, st = 0;
 int n = fscanf(f, "cpu %llu %llu %llu %llu %llu %llu %llu %llu",
                &u, &ni, &sys, &id, &io, &irq, &sirq, &st);
 fclose(f);
 if (n < 4) return cached_pct;
 unsigned long long busy = u + ni + sys + irq + sirq + st;
 unsigned long long total = busy + id + io;
 if (prev_total && total > prev_total) {
  unsigned long long d_tot = total - prev_total;
  unsigned long long d_busy = busy >= prev_busy ? (busy - prev_busy) : 0ULL;
  unsigned pct = (unsigned)((d_busy * 100ULL) / d_tot);
  cached_pct = pct > 100U ? 100U : pct;
 }
 prev_busy = busy;
 prev_total = total;
 return cached_pct;
}

static void bento_live_meter_clip(int x, int y, int w, int h, const char *label,
                                  unsigned pct, uint16_t col, uint16_t track, uint16_t fg,
                                  int cx0, int cy0, int cx1, int cy1) {
 if (pct > 100U) pct = 100U;
 text_clip(x, y, label, 1, fg, cx0, cy0, cx1, cy1);
 int bx = x + 46, bw = w - 98;
 if (bw > 16) {
  bento_fill_rr_clip(bx, y + 3, bw, h - 6, 4, track, 220U, cx0, cy0, cx1, cy1);
  int fw = (bw * (int)pct) / 100;
  if (fw < 4 && pct > 0U) fw = 4;
  if (fw > 0) bento_fill_rr_clip(bx, y + 3, fw, h - 6, 4, col, 240U, cx0, cy0, cx1, cy1);
 }
 char val[16];
 snprintf(val, sizeof val, "%3u%%", pct);
 text_clip(x + w - 46, y, val, 1, col, cx0, cy0, cx1, cy1);
}

static unsigned bento_cube_phase;
static uint64_t bento_cube_next_ms;
static int topbar_open, topbar_drag_y, topbar_anim_h;
static int hero_page, hero_slide_x, hero_drag_dx;

static __attribute__((unused)) int bento_buddy_tick(uint64_t now_ms, int visible)
{
 const uint64_t period_ms = 75;
 if (!visible) {
  bento_cube_next_ms = 0;
  return 0;
 }
 if (!bento_cube_next_ms) bento_cube_next_ms = now_ms;
 if (now_ms < bento_cube_next_ms) return 0;
 uint64_t steps = (now_ms - bento_cube_next_ms) / period_ms + 1U;
 bento_cube_phase = (bento_cube_phase + (unsigned)(steps & 63U)) & 63U;
 bento_cube_next_ms += steps * period_ms;
 return 1;
}

static __attribute__((unused)) int bento_shade_move(int height)
{
 /* Zero means released. Keep an almost closed shade attached to the finger. */
 if (height < 1) height = 1;
 if (height > BENTO_TOP_SHADE_H) height = BENTO_TOP_SHADE_H;
 if (height == topbar_drag_y) return 0;
 topbar_drag_y = topbar_anim_h = height;
 return 1;
}
static int desktop_slide_active, desktop_slide_x, desktop_slide_dir;
static uint32_t desktop_slide_gen;
static uint16_t desktop_prev_frame[W * H];
static uint16_t desktop_next_frame[W * H];
static int desktop_slide_have_frames;
static uint64_t bento_ui_anim_next_ms;

#define BENTO_EQ_X       (BENTO_RIGHT_X + 16)
#define BENTO_EQ_Y       (BENTO_ROW1_Y + 96)
#define BENTO_EQ_W       (BENTO_TILE_W - 32)
#define BENTO_EQ_H       62

static int bento_eq_active(void) {
#ifdef PD10_MUSIC_ANY_PLAYING
 return music_any_playing();
#else
 return strstr(music_status, "PLAY") != NULL || strstr(music_status, "Play") != NULL;
#endif
}

static int bento_ui_animating(void) {
 int shade_target = topbar_open ? BENTO_TOP_SHADE_H : 0;
 int hero_target = hero_page ? -BENTO_LEFT_W : 0;
 return desktop_slide_active ||
        (topbar_drag_y == 0 && topbar_anim_h != shade_target) ||
        (hero_drag_dx == 0 && hero_slide_x != hero_target);
}

static __attribute__((unused)) void bento_desktop_start_slide(int dir) {
#ifdef PD10_GPU_DL_H
 if (sgx_live_gpu_ui()) {
  if (sgx_shared) gpu_dl_copy(&sgx_shared->dl_prev, &sgx_shared->dl_cur);
 } else
#endif
  memcpy(desktop_prev_frame, pixels, sizeof desktop_prev_frame);
 desktop_slide_dir = dir >= 0 ? 1 : -1;
 desktop_slide_x = desktop_slide_dir * W;
 desktop_slide_active = 1;
 desktop_slide_have_frames = 0;
 desktop_slide_gen++;
 bento_ui_anim_next_ms = 0;
}

static __attribute__((unused)) void bento_desktop_composite_slide(void) {
#ifdef PD10_GPU_DL_H
 if (gpu_dl_active()) return;
#endif
 int sx = desktop_slide_x;
 if (sx < -W) sx = -W;
 if (sx > W) sx = W;
 if (desktop_slide_dir > 0) {
  /* Incoming page enters from right (x = sx..W), outgoing leaves left (0..sx) */
  int split = sx;
  if (split < 0) split = 0;
  if (split > W) split = W;
  int prev_off = W - split;
  for (int y = 0; y < H; y++) {
   uint16_t *dst = pixels + (size_t)y * W;
   if (split > 0)
    memcpy(dst, desktop_prev_frame + (size_t)y * W + prev_off, (size_t)split * 2U);
   if (split < W)
    memcpy(dst + split, desktop_next_frame + (size_t)y * W, (size_t)(W - split) * 2U);
  }
 } else {
  /* Incoming page enters from left (0..W+sx), outgoing leaves right (W+sx..W) */
  int split = W + sx;
  if (split < 0) split = 0;
  if (split > W) split = W;
  int next_off = W - split;
  for (int y = 0; y < H; y++) {
   uint16_t *dst = pixels + (size_t)y * W;
   if (split > 0)
    memcpy(dst, desktop_next_frame + (size_t)y * W + next_off, (size_t)split * 2U);
   if (split < W)
    memcpy(dst + split, desktop_prev_frame + (size_t)y * W, (size_t)(W - split) * 2U);
  }
 }
}

static int bento_ui_tick(uint64_t now_ms) {
 if (!bento_ui_animating()) return 0;
 if (now_ms < bento_ui_anim_next_ms) return 0;
 bento_ui_anim_next_ms = now_ms + (desktop_slide_active ? 16ULL : 20ULL);
 int changed = 0;
 if (desktop_slide_active) {
  int next = bento_ease_out(desktop_slide_x, 0, 32);
  if (next != desktop_slide_x) { desktop_slide_x = next; changed = 1; }
  if (desktop_slide_x == 0) {
   desktop_slide_active = 0;
   desktop_slide_have_frames = 0;
   changed = 1;
  }
 }
 if (topbar_drag_y == 0) {
  int target = topbar_open ? BENTO_TOP_SHADE_H : 0;
  int next = bento_ease_out(topbar_anim_h, target, 32);
  if (next != topbar_anim_h) { topbar_anim_h = next; changed = 1; }
 }
 if (hero_drag_dx == 0) {
  int target = hero_page ? -BENTO_LEFT_W : 0;
  int next = bento_ease_out(hero_slide_x, target, 34);
  if (next != hero_slide_x) { hero_slide_x = next; changed = 1; }
 }
 return changed;
}

static void bento_topbar_set_open(int open) {
 topbar_open = open ? 1 : 0;
 topbar_drag_y = 0;
 bento_ui_anim_next_ms = 0;
}

static void bento_hero_set_page(int page) {
 hero_page = page ? 1 : 0;
 hero_drag_dx = 0;
 bento_ui_anim_next_ms = 0;
}
#define BENTO_ANIM_X (BENTO_RIGHT_X + 16)
#define BENTO_ANIM_Y (BENTO_ROW2_Y + 46)
#define BENTO_ANIM_W (BENTO_TILE_W - 32)
#define BENTO_ANIM_H 138
static uint16_t bento_anim_bg[BENTO_ANIM_W * BENTO_ANIM_H];
static int bento_anim_bg_valid;

static int bento_sin64(unsigned idx) {
 static const int16_t tbl[64] = {
    0,  25,  50,  74,  98, 121, 142, 162, 181, 198, 213, 226, 237, 245, 251, 255,
  256, 255, 251, 245, 237, 226, 213, 198, 181, 162, 142, 121,  98,  74,  50,  25,
    0, -25, -50, -74, -98,-121,-142,-162,-181,-198,-213,-226,-237,-245,-251,-255,
 -256,-255,-251,-245,-237,-226,-213,-198,-181,-162,-142,-121, -98, -74, -50, -25
 };
 return tbl[idx & 63U];
}

static void bento_anim_character(int cx, int cy, int music_playing, int day,
                                 uint16_t sky, uint16_t emerald, uint16_t amber) {
 int bob = bento_sin64(bento_cube_phase * 2U) / 64;
 int wave = bento_sin64(bento_cube_phase * 3U) / 24;
 int blink = ((bento_cube_phase & 31U) >= 29U);
 int y0 = cy + bob;
 uint16_t body_c = day ? rgb(56, 189, 248) : rgb(30, 64, 115);
 uint16_t head_c = day ? rgb(224, 242, 254) : rgb(38, 78, 138);
 uint16_t visor_c = rgb(8, 15, 30);
 uint16_t eye_c = music_playing ? emerald : sky;
 uint16_t ant_c = (bento_cube_phase & 8U) ? amber : emerald;

 /* Floating sparkles */
 for (int i = 0; i < 4; i++) {
  unsigned a = (bento_cube_phase + (unsigned)i * 16U) & 63U;
  int sx = cx + (bento_sin64(a + 16U) * 78) / 256;
  int sy = cy + (bento_sin64(a) * 44) / 256;
  bento_dot(sx, sy, (i & 1) ? 2 : 3, (i & 1) ? amber : emerald);
 }

 /* Shadow on floor */
 bento_fill_rr(cx - 26, cy + 48, 52, 8, 4, rgb(4, 8, 18), 160U);

 /* Left & waving right arm */
 bento_draw_line(cx - 24, y0 + 16, cx - 38, y0 + 28 - wave / 2, sky);
 bento_dot(cx - 39, y0 + 28 - wave / 2, 4, emerald);
 bento_draw_line(cx + 24, y0 + 16, cx + 42, y0 + 12 + wave, sky);
 bento_dot(cx + 43, y0 + 12 + wave, 5, amber);

 /* Torso + feet */
 bento_fill_rr(cx - 18, y0 + 12, 36, 26, 10, body_c, 245U);
 bento_fill_rr(cx - 16, y0 + 36, 12, 9, 4, sky, 235U);
 bento_fill_rr(cx + 4, y0 + 36, 12, 9, 4, sky, 235U);
 bento_dot(cx, y0 + 24, 5, music_playing ? amber : emerald);

 /* Antenna */
 bento_draw_line(cx, y0 - 26, cx, y0 - 38, sky);
 bento_dot(cx, y0 - 40, 5, ant_c);

 /* Head + visor */
 bento_fill_rr(cx - 28, y0 - 26, 56, 40, 14, head_c, 250U);
 bento_fill_rr(cx - 22, y0 - 18, 44, 24, 8, visor_c, 255U);

 /* Music headphones when playing */
 if (music_playing) {
  bento_fill_rr(cx - 33, y0 - 16, 7, 20, 3, amber, 250U);
  bento_fill_rr(cx + 26, y0 - 16, 7, 20, 3, amber, 250U);
 }

 /* Blinking eyes + happy mouth */
 if (blink) {
  bento_draw_line(cx - 14, y0 - 8, cx - 6, y0 - 8, eye_c);
  bento_draw_line(cx + 6, y0 - 8, cx + 14, y0 - 8, eye_c);
 } else {
  bento_fill_rr(cx - 14, y0 - 13, 8, 10, 3, eye_c, 255U);
  bento_fill_rr(cx + 6, y0 - 13, 8, 10, 3, eye_c, 255U);
  bento_dot(cx - 11, y0 - 10, 1, rgb(255, 255, 255));
  bento_dot(cx + 9, y0 - 10, 1, rgb(255, 255, 255));
 }
 bento_draw_line(cx - 5, y0 + 1, cx + 5, y0 + 1, emerald);
}

static void bento_background(int night, int day) {
 sgx_wall_visible = 0;
#ifdef PD10_GPU_DL_H
 if (gpu_dl_active()) {
  if (!night && have_photo) {
   gpu_dl_image_clip(GPU_IMG_PHOTO, 0, 0, W, H, 0, 0xffffffffU, 0, 0, W, H);
   return;
  }
  gpu_dl_bg_mesh(night ? 2 : day ? 1 : 0);
  return;
 }
#endif
 if (!night && have_photo) { memcpy(pixels, photo, sizeof(photo)); return; }
 if (!night && !day && sgx_wall()) { sgx_wall_visible = 1; return; }
 for (int y = 0; y < H; y++) {
  for (int x = 0; x < W; x++) {
   unsigned r, g, b;
   if (night) {
    int dx = x - 512, dy = y - 280;
    int glow = 26 - (dx * dx + dy * dy) / 26000;
    if (glow < 0) glow = 0;
    r = 6 + (unsigned)glow; g = 6 + (unsigned)(glow / 3); b = 10;
   } else if (day) {
    int dx = x - 820, dy = y - 120;
    int sun = 40 - (dx * dx + dy * dy) / 14000;
    if (sun < 0) sun = 0;
    r = 216 + (unsigned)(sun / 2) + (unsigned)(x * 16 / W);
    g = 230 + (unsigned)(sun / 3) - (unsigned)(y * 12 / H);
    b = 246 - (unsigned)(y * 18 / H);
   } else {
    /* Aurora Dark mesh matching pd10-gpu-ui-mock.html */
    int d1 = (x - 210) * (x - 210) + (y - 110) * (y - 110);
    int d2 = (x - 810) * (x - 810) + (y - 190) * (y - 190);
    int d3 = (x - 520) * (x - 520) + (y - 510) * (y - 510);
    int g1 = 92 - d1 / 2900; if (g1 < 0) g1 = 0;
    int g2 = 105 - d2 / 3100; if (g2 < 0) g2 = 0;
    int g3 = 72 - d3 / 3600; if (g3 < 0) g3 = 0;
    r = 10 + (unsigned)(g2 * 2 / 3) + (unsigned)(y * 8 / H);
    g = 17 + (unsigned)(g1 * 3 / 4) + (unsigned)(g3 / 2);
    b = 34 + (unsigned)g1 + (unsigned)g2 + (unsigned)(g3 * 2 / 3);
    if (r > 255) r = 255;
    if (g > 255) g = 255;
    if (b > 255) b = 255;
   }
   pixels[y * W + x] = rgb(r, g, b);
  }
 }
}

static void bento_dock_render(int active_tab, int day, int night) {
 uint16_t bar_fill = day ? rgb(245, 249, 253) : night ? rgb(9, 9, 11) : rgb(10, 17, 32);
 uint16_t line_col = day ? rgb(15, 23, 42) : night ? rgb(251, 146, 60) : rgb(255, 255, 255);
 uint16_t fg = day ? rgb(15, 23, 42) : night ? rgb(251, 191, 126) : rgb(226, 232, 240);
 uint16_t active_bg = day ? rgb(15, 23, 42) : night ? rgb(251, 146, 60) : rgb(255, 255, 255);
 unsigned active_a = day ? 38U : night ? 52U : 56U;
 bento_fill_rr(0, BENTO_DOCK_Y, W, BENTO_DOCK_H, 0, bar_fill, day ? 225U : 196U);
 bento_hline(0, BENTO_DOCK_Y, W, line_col, day ? 32U : 36U);
 static const char *labels[6] = {"Start", "Muzyka", "Zdjęcia", "Kalendarz", "Zegar", "Ustawienia"};
 for (int i = 0; i < 6; i++) {
  int bx = BENTO_DOCK_X0 + i * (BENTO_DOCK_BTN_W + BENTO_DOCK_GAP);
  if (i == active_tab)
   bento_glass(bx, BENTO_DOCK_BTN_Y, BENTO_DOCK_BTN_W, BENTO_DOCK_BTN_H, 12,
               active_bg, active_a, line_col, day ? 52U : 70U);
  else
   bento_fill_rr(bx, BENTO_DOCK_BTN_Y, BENTO_DOCK_BTN_W, BENTO_DOCK_BTN_H, 12,
                 active_bg, day ? 10U : 16U);
  int tw = text_cols(labels[i]) * 10;
  text_clip(bx + (BENTO_DOCK_BTN_W - tw) / 2, BENTO_DOCK_BTN_Y + 13,
            labels[i], 1, fg, bx + 6, BENTO_DOCK_BTN_Y + 4,
            bx + BENTO_DOCK_BTN_W - 6, BENTO_DOCK_BTN_Y + BENTO_DOCK_BTN_H - 4);
 }
}

static void bento_render_mini_calendar(int ox, time_t now, int day,
                                       uint16_t card_fill, uint16_t card_brd,
                                       uint16_t fg, uint16_t muted,
                                       uint16_t sky, uint16_t emerald, uint16_t amber) {
 int cx0 = BENTO_LEFT_X + 6, cy0 = BENTO_ROW1_Y + 6;
 int cx1 = BENTO_LEFT_X + BENTO_LEFT_W - 6, cy1 = BENTO_ROW1_Y + BENTO_HERO_H - 36;
 int x0 = BENTO_LEFT_X + ox;
 int y0 = BENTO_ROW1_Y;
 int today_y = 0, today_m = 0, today_d = 0;
 struct tm tm_now;
 if (clock_valid(now) && localtime_r(&now, &tm_now)) {
  today_y = tm_now.tm_year + 1900;
  today_m = tm_now.tm_mon + 1;
  today_d = tm_now.tm_mday;
 }
 if (cal_view_year < 2020 || cal_view_month < 1 || cal_view_month > 12) {
  cal_view_year = today_y ? today_y : 2026;
  cal_view_month = today_m ? today_m : 12;
  cal_view_day = today_d ? today_d : 25;
 }

 /* Header: Month Year + < > step pills */
 char hdr_title[40];
 snprintf(hdr_title, sizeof hdr_title, "%s %d", calendar_month_name(cal_view_month), cal_view_year);
 text_clip(x0 + 20, y0 + 20, hdr_title, 2, fg,
           cx0 + 10, cy0 + 8, cx1 - 102, y0 + 54);
 bento_glass_clip(x0 + 312, y0 + 16, 36, 32, 8, card_fill, 90U, card_brd, 90U, cx0, cy0, cx1, cy1);
 text_clip(x0 + 325, y0 + 24, "<", 1, fg, cx0, cy0, cx1, cy1);
 bento_glass_clip(x0 + 354, y0 + 16, 36, 32, 8, card_fill, 90U, card_brd, 90U, cx0, cy0, cx1, cy1);
 text_clip(x0 + 367, y0 + 24, ">", 1, fg, cx0, cy0, cx1, cy1);
 bento_hline_clip(x0 + 18, y0 + 54, BENTO_LEFT_W - 36, card_brd, 42U, cx0, cy0, cx1, cy1);

 /* Weekday headers */
 static const char *wd[7] = {"PN", "WT", "ŚR", "CZ", "PT", "SB", "ND"};
 int gx0 = x0 + 18, cw = 52, gap_x = 1;
 for (int c = 0; c < 7; c++) {
  int wx = gx0 + c * (cw + gap_x);
  text_clip(wx + 16, y0 + 62, wd[c], 1, c >= 5 ? amber : muted, cx0, cy0, cx1, cy1);
 }

 /* 7x6 compact grid */
 int first_dow = calendar_dow_mon0(cal_view_year, cal_view_month, 1);
 int total_days = month_days(cal_view_year, cal_view_month);
 int gy0 = y0 + 82, ch = 33, gap_y = 3;
 for (int cell = 0; cell < 42; cell++) {
  int d = cell - first_dow + 1;
  if (d < 1 || d > total_days) continue;
  int row = cell / 7, col = cell % 7;
  int bx = gx0 + col * (cw + gap_x);
  int by = gy0 + row * (ch + gap_y);
  int is_today = (cal_view_year == today_y && cal_view_month == today_m && d == today_d);
  int is_sel = (d == cal_view_day);
  int has_ev = calendar_has_event(d, cal_view_month);
  if (is_sel)
   bento_glass_clip(bx + 2, by, cw - 4, ch, 8, sky, 175U, sky, 230U, cx0, cy0, cx1, cy1);
  else if (is_today)
   bento_glass_clip(bx + 2, by, cw - 4, ch, 8, emerald, 68U, emerald, 210U, cx0, cy0, cx1, cy1);
  else if (day)
   bento_fill_rr_clip(bx + 2, by, cw - 4, ch, 7, rgb(15, 23, 42), 14U, cx0, cy0, cx1, cy1);
  else
   bento_fill_rr_clip(bx + 2, by, cw - 4, ch, 7, rgb(255, 255, 255), 14U, cx0, cy0, cx1, cy1);

  char ds[16];
  snprintf(ds, sizeof ds, "%d", d);
  uint16_t dfg = is_sel ? rgb(255, 255, 255) : is_today ? emerald : col >= 5 ? amber : fg;
  text_clip(bx + (d < 10 ? 21 : 16), by + 8, ds, 1, dfg, cx0, cy0, cx1, cy1);
  if (has_ev)
   bento_dot_clip(bx + cw / 2, by + ch - 6, 2, amber, 255U, cx0, cy0, cx1, cy1);
 }

 /* Bottom selected-day summary + link to full calendar */
 int sel_dow = calendar_dow_mon0(cal_view_year, cal_view_month, cal_view_day);
 char sel_line[64];
 snprintf(sel_line, sizeof sel_line, "%02d.%02d • %s", cal_view_day, cal_view_month, calendar_dow_name(sel_dow));
 bento_hline_clip(x0 + 18, y0 + 298, BENTO_LEFT_W - 36, card_brd, 36U, cx0, cy0, cx1, cy1);
 text_clip(x0 + 20, y0 + 305, sel_line, 1, muted, cx0 + 10, y0 + 300, x0 + 278, y0 + 324);
 text_clip(x0 + 286, y0 + 305, "Pełny ->", 1, sky, cx0, y0 + 300, cx1, y0 + 324);
}

/* Unified UI dirty-rect + automatic layer cache (static base vs dynamic Hero / Shade). */
static int ui_dirty_x0, ui_dirty_y0, ui_dirty_x1 = W, ui_dirty_y1 = H;
static int bento_on_screen;

static __attribute__((unused)) void ui_dirty_full(void) {
 ui_dirty_x0 = 0; ui_dirty_y0 = 0; ui_dirty_x1 = W; ui_dirty_y1 = H;
}

static __attribute__((unused)) void ui_dirty_set(int x, int y, int w, int h) {
 if (x < 0) { w += x; x = 0; }
 if (y < 0) { h += y; y = 0; }
 if (x + w > W) w = W - x;
 if (y + h > H) h = H - y;
 if (w <= 0 || h <= 0) { ui_dirty_full(); return; }
 ui_dirty_x0 = x; ui_dirty_y0 = y; ui_dirty_x1 = x + w; ui_dirty_y1 = y + h;
}

static uint16_t bento_home_cache[W * H];
static uint16_t bento_hero_bg[BENTO_LEFT_W * BENTO_HERO_H];
static int bento_home_cache_valid;
static int bento_prev_sh;
static uint64_t bento_base_cache_key;
static uint64_t bento_hero_cache_key;

static uint64_t bento_fnv_u64(uint64_t h, uint64_t v) {
 h ^= v;
 return h * 1099511628211ULL;
}

static uint64_t bento_fnv_str(uint64_t h, const char *s) {
 if (!s) return h;
 for (int i = 0; i < 32 && s[i]; i++) {
  h ^= (unsigned char)s[i];
  h *= 1099511628211ULL;
 }
 return h;
}

static void bento_blit_hero_region(uint16_t *dst, int dst_stride, const uint16_t *src, int src_stride) {
 for (int r = 0; r < BENTO_HERO_H; r++)
  memcpy(dst + r * dst_stride, src + r * src_stride, (size_t)BENTO_LEFT_W * sizeof(uint16_t));
}

static void bento_render_hero_content(time_t now, int day, int snoozed, int shade_h,
                                      const char *stamp, const char *date,
                                      uint16_t card_fill, uint16_t card_brd,
                                      uint16_t fg, uint16_t muted,
                                      uint16_t sky, uint16_t emerald, uint16_t amber) {
 char alarm_line[96];
 if (BENTO_ROW1_Y + 2 < shade_h + 6) rect(BENTO_LEFT_X + 24, BENTO_ROW1_Y + 2, 120, 3, hero_page ? emerald : sky);
 else sgx_accent(BENTO_LEFT_X + 24, BENTO_ROW1_Y + 2, 120, 3, hero_page ? emerald : sky);

 int ox = hero_slide_x + hero_drag_dx;
 if (ox < -BENTO_LEFT_W) ox = -BENTO_LEFT_W;
 if (ox > 0) ox = 0;
 int hcx0 = BENTO_LEFT_X + 6, hcy0 = BENTO_ROW1_Y + 6;
 int hcx1 = BENTO_LEFT_X + BENTO_LEFT_W - 6, hcy1 = BENTO_ROW1_Y + BENTO_HERO_H - 28;

 /* Page 0: Clock + Weather + Agenda */
 if (ox > -BENTO_LEFT_W) {
  int p0x = BENTO_LEFT_X + ox;
  int ac_x = BENTO_ALARM_X + ox;
  text_clip(p0x + 20, BENTO_ROW1_Y + 22, date, 1, muted,
            hcx0 + 10, BENTO_ROW1_Y + 14, (ac_x - 8 < hcx1 ? ac_x - 8 : hcx1), BENTO_ROW1_Y + 44);
  if (alarm_home_badge(alarm_line, sizeof alarm_line, snoozed)) {
   bento_glass_clip(ac_x, BENTO_ALARM_Y, BENTO_ALARM_W, BENTO_ALARM_H, BENTO_ALARM_H / 2,
                    amber, 44U, amber, 90U, hcx0, hcy0, hcx1, hcy1);
   int tw = text_cols(alarm_line) * 10;
   int tx = ac_x + (BENTO_ALARM_W - tw) / 2;
   if (tx < ac_x + 6) tx = ac_x + 6;
   text_clip(tx, BENTO_ALARM_Y + 5, alarm_line, 1, day ? amber : rgb(254, 243, 199),
             hcx0 + 4, BENTO_ALARM_Y + 1, hcx1 - 4, BENTO_ALARM_Y + BENTO_ALARM_H - 1);
  } else {
   bento_glass_clip(ac_x + 34, BENTO_ALARM_Y, BENTO_ALARM_W - 34, BENTO_ALARM_H, BENTO_ALARM_H / 2,
                    card_fill, 28U, card_brd, 48U, hcx0, hcy0, hcx1, hcy1);
   text_clip(ac_x + 48, BENTO_ALARM_Y + 5, "Budzik: brak", 1, muted,
             hcx0 + 4, BENTO_ALARM_Y + 1, hcx1 - 4, BENTO_ALARM_Y + BENTO_ALARM_H - 1);
  }
  /* Hero clock: 5 glyphs at scale=7 (350x119) centered in 404px card, above weather (y=260) */
  text_clip(BENTO_LEFT_X + ox + (BENTO_LEFT_W - 350) / 2, BENTO_ROW1_Y + 64, stamp, 7, fg,
            hcx0 + 6, BENTO_ROW1_Y + 54, hcx1 - 6, BENTO_ROW1_Y + 196);
  /* Real weather line inside Hero card with stylized icon */
  {
   const char *wdesc = weather_view, *wsp = strchr(weather_view, ' ');
   if (weather_code >= 0 && wsp && (size_t)(wsp - weather_view) < 32) {
    char temp[32];
    size_t tn = (size_t)(wsp - weather_view);
    memcpy(temp, weather_view, tn);
    temp[tn] = 0;
    bento_draw_weather_icon(p0x + 34, BENTO_ROW1_Y + 216, weather_code, day, hcx0, hcy0, hcx1, hcy1);
    text_clip(p0x + 56, BENTO_ROW1_Y + 204, temp, 2, fg,
              hcx0 + 6, BENTO_ROW1_Y + 200, hcx1 - 6, BENTO_ROW1_Y + 240);
    text_clip(p0x + 222, BENTO_ROW1_Y + 212, wsp + 1, 1, muted,
              hcx0 + 6, BENTO_ROW1_Y + 206, hcx1 - 6, BENTO_ROW1_Y + 236);
   } else {
    text_clip(p0x + 22, BENTO_ROW1_Y + 212, wdesc, 1, muted,
              hcx0 + 6, BENTO_ROW1_Y + 206, hcx1 - 6, BENTO_ROW1_Y + 236);
   }
  }
  /* Real calendar event wrapped inside Hero card (max 3 lines) */
  bento_hline_clip(p0x + 20, BENTO_ROW1_Y + 242, BENTO_LEFT_W - 40, card_brd, 36U, hcx0, hcy0, hcx1, hcy1);
  calendar_lines = text_wrap_clip(p0x + 22, BENTO_ROW1_Y + 250, net_agenda, 1, fg, 35, 3,
                                  hcx0 + 14, BENTO_ROW1_Y + 246, hcx1 - 14, BENTO_ROW1_Y + 306);
  bento_hline_clip(p0x + 20, BENTO_ROW1_Y + 312, BENTO_LEFT_W - 40, card_brd, 36U, hcx0, hcy0, hcx1, hcy1);
 }

 /* Page 1: Mini-Calendar sliding right into the exact same Hero card */
 if (ox < 0) {
  bento_render_mini_calendar(ox + BENTO_LEFT_W, now, day, card_fill, card_brd, fg, muted, sky, emerald, amber);
 }

 /* Bottom Carousel Footer: hint + page indicator dots [o .] */
 int dot_y = BENTO_ROW1_Y + BENTO_HERO_H - 16;
 int dot_cx = BENTO_LEFT_X + BENTO_LEFT_W / 2;
 if (hero_page == 0)
  bento_fill_rr(dot_cx - 16, dot_y - 3, 18, 6, 3, sky, 240U);
 else
  bento_dot(dot_cx - 10, dot_y, 3, card_brd);
 if (hero_page == 1)
  bento_fill_rr(dot_cx - 2, dot_y - 3, 18, 6, 3, emerald, 240U);
 else
  bento_dot(dot_cx + 10, dot_y, 3, card_brd);
 text_clip(BENTO_LEFT_X + 20, BENTO_ROW1_Y + BENTO_HERO_H - 22,
           hero_page ? "Zegar" : "Budzik", 1, muted,
           BENTO_LEFT_X + 16, BENTO_ROW1_Y + BENTO_HERO_H - 26, dot_cx - 24, BENTO_ROW1_Y + BENTO_HERO_H - 4);
 text_clip(BENTO_LEFT_X + BENTO_LEFT_W - 114, BENTO_ROW1_Y + BENTO_HERO_H - 22,
           hero_page ? "<- Przesuń" : "Kalend. ->", 1, hero_page ? emerald : sky,
           dot_cx + 24, BENTO_ROW1_Y + BENTO_HERO_H - 26, BENTO_LEFT_X + BENTO_LEFT_W - 14, BENTO_ROW1_Y + BENTO_HERO_H - 4);
}

static void bento_render_home(time_t now, int night, int preview_mode) {
 struct tm t;
 char stamp[64], date[64], alarm_line[96], wifi_pill[48], bat_pill[32];
 char sd_short[24], usb_short[24], gpu_pill[32];
 localtime_r(&now, &t);
 int day = !night && ui_daylight;
 int valid = clock_valid(now), snoozed = !strncmp(net_alarm, "ALARM SNOOZED", 13);

 if (!valid) { strcpy(stamp, "--:--"); strcpy(date, "Dotknij aby ustawić czas"); }
 else {
  strftime(stamp, sizeof stamp, "%H:%M", &t);
  strftime(date, sizeof date, "%a • %d %b %Y", &t);
  if (clock_estimated) snprintf(date, sizeof date, "SZACOWANY • USTAW ZEGAR");
 }

 uint16_t card_fill = day ? rgb(255, 255, 255) : night ? rgb(9, 9, 11) : rgb(15, 23, 42);
 uint16_t card_top = day ? rgb(255, 255, 255) : night ? rgb(18, 16, 18) : rgb(24, 36, 62);
 uint16_t card_bot = day ? rgb(236, 244, 252) : night ? rgb(6, 6, 8) : rgb(10, 17, 34);
 uint16_t hi_col = day ? rgb(255, 255, 255) : night ? rgb(251, 146, 60) : rgb(226, 232, 240);
 unsigned hi_a = day ? 140U : night ? 75U : 58U;
 unsigned card_a = day ? 196U : night ? 210U : 158U;
 uint16_t card_brd = day ? rgb(15, 23, 42) : night ? rgb(251, 146, 60) : rgb(148, 163, 184);
 unsigned brd_a = day ? 34U : night ? 62U : 68U;
 uint16_t fg = day ? rgb(15, 23, 42) : night ? rgb(251, 191, 126) : rgb(241, 245, 249);
 uint16_t muted = day ? rgb(71, 85, 105) : night ? rgb(180, 125, 80) : rgb(161, 187, 203);
 uint16_t emerald = day ? rgb(5, 150, 105) : rgb(52, 211, 153);
 uint16_t sky = day ? rgb(2, 132, 199) : rgb(56, 189, 248);
 uint16_t amber = day ? rgb(217, 119, 6) : rgb(251, 191, 36);
 uint16_t violet = day ? rgb(109, 40, 217) : rgb(196, 181, 253);

 snprintf(gpu_pill, sizeof gpu_pill, "%s",
          sgx_active ? "SGX531 • DPI" : sgx_wall_visible ? "SGX531 • BG" : "SGX531 • CPU");
 if (battery.pct >= 0 && battery.mv >= 0)
  snprintf(bat_pill, sizeof bat_pill, "%d%% %d.%02dV", battery.pct, battery.mv / 1000, (battery.mv % 1000) / 10);
 else
  snprintf(bat_pill, sizeof bat_pill, "%s", battery.external == 1 ? "AC" : "BAT --");
 snprintf(sd_short, sizeof sd_short, "%s", strstr(sd_label, "CARD") ? "OK" : "WAIT");
 snprintf(usb_short, sizeof usb_short, "%s", strstr(usb_label, "CONNECTED") ? "HOST" : strstr(usb_label, "SD") ? "MSC" : "CHG");

 int sh_now = topbar_drag_y > 0 ? topbar_drag_y : topbar_anim_h;
 if (sh_now > BENTO_TOP_SHADE_H) sh_now = BENTO_TOP_SHADE_H;
 int shade_h = topbar_drag_y > 0 ? topbar_drag_y : (topbar_anim_h > 0 ? topbar_anim_h : (topbar_open ? BENTO_TOP_SHADE_H : 0));

 /* Layer 0 key: static desktop outside Hero content & Top Bar shade */
 uint64_t base_key = 14695981039346656037ULL;
 base_key = bento_fnv_u64(base_key, (uint64_t)(now / 60));
 base_key = bento_fnv_u64(base_key, (uint64_t)((day << 0) | (night << 1) | (preview_mode << 2) | (have_photo << 3) | (sgx_active << 4) | (sgx_wall_visible << 5) | (clock_estimated << 6)));
 base_key = bento_fnv_u64(base_key, (uint64_t)(uint32_t)wifi_data.state);
 base_key = bento_fnv_u64(base_key, (uint64_t)(uint32_t)battery.pct);
 base_key = bento_fnv_u64(base_key, (uint64_t)(uint32_t)battery.external);
 base_key = bento_fnv_str(base_key, sd_short);
 base_key = bento_fnv_str(base_key, usb_short);
 base_key = bento_fnv_str(base_key, music_status);
#ifdef PD10_MUSIC_ANY_PLAYING
 base_key = bento_fnv_str(base_key, music_radio_title);
 base_key = bento_fnv_str(base_key, music_radio_local_status);
 base_key = bento_fnv_str(base_key, music_playback);
 base_key = bento_fnv_str(base_key, music_cast_status);
 base_key = bento_fnv_u64(base_key, (uint64_t)(music_output_cast ? 1 : 0));
#endif
 base_key = bento_fnv_str(base_key, photo_label);

 /* Layer 1 key: Hero Clock / Mini-Calendar carousel content only */
 uint64_t hero_key = 14695981039346656037ULL;
 hero_key = bento_fnv_u64(hero_key, (uint64_t)(now / 60));
 hero_key = bento_fnv_u64(hero_key, (uint64_t)((day << 0) | (snoozed << 1) | (alarm_home_active() << 2) | (clock_estimated << 3)));
 hero_key = bento_fnv_u64(hero_key, (uint64_t)(uint32_t)hero_page);
 hero_key = bento_fnv_u64(hero_key, (uint64_t)(uint32_t)hero_slide_x);
 hero_key = bento_fnv_u64(hero_key, (uint64_t)(uint32_t)hero_drag_dx);
 hero_key = bento_fnv_u64(hero_key, (uint64_t)(uint32_t)weather_code);
 hero_key = bento_fnv_u64(hero_key, (uint64_t)(uint32_t)(cal_view_year * 512 + cal_view_month * 32 + cal_view_day));
 hero_key = bento_fnv_u64(hero_key, cal_events_hash);
 hero_key = bento_fnv_str(hero_key, net_agenda);
 hero_key = bento_fnv_str(hero_key, weather_view);

 int use_cpu_cache = 1;
#ifdef PD10_GPU_DL_H
 if (gpu_dl_active()) use_cpu_cache = 0;
#endif
 if (use_cpu_cache && !night && bento_home_cache_valid && bento_base_cache_key == base_key) {
  int hero_changed = (bento_hero_cache_key != hero_key);
  if (sh_now == 0) {
   if (bento_on_screen && bento_prev_sh == 0 && hero_changed) {
    /* Fast Hero-only path: restore Hero card glass (282 KB), redraw Hero, dirty-rect blit Hero only */
    bento_blit_hero_region(pixels + BENTO_ROW1_Y * W + BENTO_LEFT_X, W, bento_hero_bg, BENTO_LEFT_W);
    bento_render_hero_content(now, day, snoozed, 0, stamp, date, card_fill, card_brd, fg, muted, sky, emerald, amber);
    bento_blit_hero_region(bento_home_cache + BENTO_ROW1_Y * W + BENTO_LEFT_X, W, pixels + BENTO_ROW1_Y * W + BENTO_LEFT_X, W);
    bento_hero_cache_key = hero_key;
    ui_dirty_set(BENTO_LEFT_X, BENTO_ROW1_Y, BENTO_LEFT_W, BENTO_HERO_H);
    bento_prev_sh = 0;
    bento_on_screen = 1;
    return;
   }
   /* Returning from another screen or closing shade: restore cached desktop in ~2 ms */
   memcpy(pixels, bento_home_cache, sizeof bento_home_cache);
   if (hero_changed) {
    bento_blit_hero_region(pixels + BENTO_ROW1_Y * W + BENTO_LEFT_X, W, bento_hero_bg, BENTO_LEFT_W);
    bento_render_hero_content(now, day, snoozed, 0, stamp, date, card_fill, card_brd, fg, muted, sky, emerald, amber);
    bento_blit_hero_region(bento_home_cache + BENTO_ROW1_Y * W + BENTO_LEFT_X, W, pixels + BENTO_ROW1_Y * W + BENTO_LEFT_X, W);
    bento_hero_cache_key = hero_key;
   }
   ui_dirty_full();
   bento_prev_sh = 0;
   bento_on_screen = 1;
   return;
  }
  /* Fast Shade path: sync Hero if needed, restore only rows touched by shade during motion */
  if (hero_changed) {
   bento_blit_hero_region(bento_home_cache + BENTO_ROW1_Y * W + BENTO_LEFT_X, W, bento_hero_bg, BENTO_LEFT_W);
   memcpy(pixels, bento_home_cache, sizeof bento_home_cache);
   bento_render_hero_content(now, day, snoozed, shade_h, stamp, date, card_fill, card_brd, fg, muted, sky, emerald, amber);
   bento_blit_hero_region(bento_home_cache + BENTO_ROW1_Y * W + BENTO_LEFT_X, W, pixels + BENTO_ROW1_Y * W + BENTO_LEFT_X, W);
   bento_hero_cache_key = hero_key;
  } else {
   int shade_moving = (topbar_drag_y > 0) || (topbar_anim_h != (topbar_open ? BENTO_TOP_SHADE_H : 0));
   if (shade_moving && bento_on_screen && bento_prev_sh > 0 && bento_prev_sh < BENTO_TOP_SHADE_H) {
    int rows = (sh_now > bento_prev_sh ? sh_now : bento_prev_sh) + 16;
    if (rows > H) rows = H;
    memcpy(pixels, bento_home_cache, (size_t)rows * W * sizeof(uint16_t));
   } else {
    memcpy(pixels, bento_home_cache, sizeof bento_home_cache);
   }
  }
  goto draw_shade;
 }

 bento_background(night, day);
 snprintf(gpu_pill, sizeof gpu_pill, "%s",
          sgx_live_gpu_ui() ? "SGX531 • GPU UI" : sgx_active ? "SGX531 • DPI" : sgx_wall_visible ? "SGX531 • BG" : "SGX531 • CPU");

 /* Top Status Bar (h=44); leave right edge unoccluded when showing a photo */
 if (!(!night && have_photo)) {
  bento_fill_rr(0, 0, W, BENTO_TOP_H, 0, day ? rgb(248, 250, 252) : rgb(9, 14, 26), day ? 215U : 190U);
  bento_hline(0, BENTO_TOP_H - 1, W, card_brd, day ? 36U : 42U);
  bento_fill_rr(W / 2 - 26, 38, 52, 4, 2, card_brd, 160U);
 } else {
  bento_fill_rr(0, 0, 504, BENTO_TOP_H, 12, day ? rgb(248, 250, 252) : rgb(9, 14, 26), 196U);
 }
 text_clip(20, 14, stamp, 1, fg, 16, 6, 82, 38);
 bento_pill(88, 10, 152, 24, emerald, day ? 38U : 52U, emerald, 96U, gpu_pill, emerald);
 snprintf(wifi_pill, sizeof wifi_pill, "%s",
          wifi_data.state == W_IP ? "Wi-Fi: OK" : "Wi-Fi: Ustaw");
 bento_pill(BENTO_WIFI_X, BENTO_WIFI_Y, BENTO_WIFI_W, BENTO_WIFI_H,
            sky, day ? 34U : 46U, sky, 88U, wifi_pill, day ? sky : rgb(186, 230, 253));
 text_clip(584, 15, sd_label, 1, muted, 512, 8, 840, 36);
 bento_glass(856, 10, 148, 24, 12, card_fill, day ? 120U : 42U, card_brd, 55U);
 bento_dot(872, 22, 4, battery.external == 1 ? sky : emerald);
 text_clip(884, 15, bat_pill, 1, fg, 880, 11, 998, 34);

 if (night) {
  bento_home_cache_valid = 0;
  bento_on_screen = 0;
  ui_dirty_full();
  bento_glass_elevated(40, 68, W - 80, 444, 24, card_top, card_bot, 214U, card_brd, 72U, hi_col, hi_a);
  text_clip(68, 92, "NANO HOME • TRYB NOCNY OLED", 1, muted, 64, 86, 700, 120);
  if (!sgx_digits(stamp, 1, amber)) text(260, 176, stamp, 10, amber);
  text(350, 352, date, 2, muted);
  if (alarm_home_badge(alarm_line, sizeof alarm_line, snoozed)) {
   int aw = text_cols(alarm_line) * 10, ax = (W - aw) / 2;
   if (ax < 80) ax = 80;
   bento_pill(ax - 18, 412, aw + 36, 32, amber, 44U, amber, 92U, alarm_line, amber);
  }
  bento_dock_render(3, day, night);
  return;
 }

 /* Left Column: Hero Clock / Mini-Calendar Carousel Card (x=16, y=56, w=404, h=350) */
 bento_glass_elevated(BENTO_LEFT_X, BENTO_ROW1_Y, BENTO_LEFT_W, BENTO_HERO_H, 16,
                      card_top, card_bot, card_a, card_brd, brd_a, hi_col, hi_a);
 if (use_cpu_cache)
  bento_blit_hero_region(bento_hero_bg, BENTO_LEFT_W, pixels + BENTO_ROW1_Y * W + BENTO_LEFT_X, W);
 bento_render_hero_content(now, day, snoozed, shade_h, stamp, date, card_fill, card_brd, fg, muted, sky, emerald, amber);

 /* Left Bottom: Quick Hardware Status Strip (x=16, y=418, w=404, h=114) */
 bento_glass_elevated(BENTO_LEFT_X, BENTO_HW_Y, BENTO_LEFT_W, BENTO_HW_H, 16,
                      card_top, card_bot, card_a, card_brd, brd_a, hi_col, hi_a);
 text_clip(BENTO_LEFT_X + 16, BENTO_HW_Y + 14, "Silnik SGX531 + Hardware", 1, fg,
           BENTO_LEFT_X + 12, BENTO_HW_Y + 10, BENTO_LEFT_X + 272, BENTO_HW_Y + 36);
 text_clip(BENTO_LEFT_X + 280, BENTO_HW_Y + 14,
           preview_mode ? "HOST PREVIEW" : sgx_live_gpu_ui() ? "GPU 100%" : sgx_wall_visible ? "GPU BG OK" : "CPU FB",
           1, emerald, BENTO_LEFT_X + 276, BENTO_HW_Y + 10, BENTO_LEFT_X + BENTO_LEFT_W - 14, BENTO_HW_Y + 36);
 snprintf(sd_short, sizeof sd_short, "%s",
#ifdef NANO_SD_UI_H
          sd_ui_has_error() ? "BŁĄD!" :
#endif
          strstr(sd_label, "CARD") || strstr(sd_label, "LOCAL") ? "OK" : "WAIT");
 snprintf(usb_short, sizeof usb_short, "%s", strstr(usb_label, "CONNECTED") ? "HOST" : strstr(usb_label, "SD") ? "MSC" : "CHG");
 const char *hw_k[3] = {"GPU BIF", "Karta SD", "USB"};
 const char *hw_v[3] = {sgx_live_gpu_ui() ? "GPU UI" : (sgx_wall_visible || sgx_active ? "SGX OK" : "CPU"), sd_short, usb_short};
 uint16_t hw_c[3] = {emerald,
#ifdef NANO_SD_UI_H
                     sd_ui_has_error() ? rgb(248, 113, 113) : sky,
#else
                     sky,
#endif
                     violet};
 for (int i = 0; i < 3; i++) {
  int mx = BENTO_LEFT_X + 14 + i * 128;
  bento_glass(mx, BENTO_HW_Y + 42, 120, 58, 10,
              day ? rgb(15, 23, 42) : rgb(255, 255, 255), 18U, card_brd, 36U);
  text_clip(mx + 12, BENTO_HW_Y + 50, hw_k[i], 1, muted, mx + 6, BENTO_HW_Y + 46, mx + 114, BENTO_HW_Y + 70);
  text_clip(mx + 12, BENTO_HW_Y + 74, hw_v[i], 1, hw_c[i], mx + 6, BENTO_HW_Y + 68, mx + 114, BENTO_HW_Y + 96);
 }

 /* Right Row 1 Col 1: Music Mini Tile (x=432, y=56, w=282, h=232) */
 bento_glass_elevated(BENTO_RIGHT_X, BENTO_ROW1_Y, BENTO_TILE_W, BENTO_TILE_H, 16,
                      card_top, card_bot, card_a, card_brd, brd_a, hi_col, hi_a);
#ifdef PD10_MUSIC_ANY_PLAYING
 {
  int r_live = music_radio_active(), s_live = music_spotify_active();
  uint16_t m_acc = r_live ? emerald : s_live ? rgb(34, 197, 94) : sky;
  if (BENTO_ROW1_Y + 2 < shade_h + 6) rect(BENTO_RIGHT_X + 20, BENTO_ROW1_Y + 2, 64, 3, m_acc);
  else sgx_accent(BENTO_RIGHT_X + 20, BENTO_ROW1_Y + 2, 64, 3, m_acc);
  text(BENTO_RIGHT_X + 16, BENTO_ROW1_Y + 16, music_active_source_badge(), 1, (r_live || s_live) ? m_acc : muted);
  text(BENTO_RIGHT_X + BENTO_TILE_W - 76, BENTO_ROW1_Y + 16, r_live ? "Radio" : s_live ? "Spotify" : "Otwórz", 1, m_acc);
 }
#else
 if (BENTO_ROW1_Y + 2 < shade_h + 6) rect(BENTO_RIGHT_X + 20, BENTO_ROW1_Y + 2, 64, 3, sky);
 else sgx_accent(BENTO_RIGHT_X + 20, BENTO_ROW1_Y + 2, 64, 3, sky);
 text(BENTO_RIGHT_X + 16, BENTO_ROW1_Y + 16, "MUZYKA", 1, muted);
 text(BENTO_RIGHT_X + BENTO_TILE_W - 76, BENTO_ROW1_Y + 16, "Otwórz", 1, sky);
#endif
 char m_summary[72];
#ifdef PD10_MUSIC_ANY_PLAYING
 music_widget_summary(m_summary, sizeof m_summary);
#else
 snprintf(m_summary, sizeof m_summary, "%.71s", music_status);
#endif
 text_wrap_clip(BENTO_RIGHT_X + 16, BENTO_ROW1_Y + 46, m_summary, 1, fg, 24, 2,
                BENTO_RIGHT_X + 14, BENTO_ROW1_Y + 42, BENTO_RIGHT_X + BENTO_TILE_W - 14, BENTO_ROW1_Y + 86);
 bento_mini_eq(BENTO_EQ_X, BENTO_EQ_Y, BENTO_EQ_W, BENTO_EQ_H,
               bento_eq_active(), bento_cube_phase, sky, emerald);
 bento_glass(BENTO_RIGHT_X + 16, BENTO_ROW1_Y + 174, 52, 40, 12, card_fill, 30U, card_brd, 54U);
 text(BENTO_RIGHT_X + 32, BENTO_ROW1_Y + 187, "<<", 1, fg);
 bento_fill_rr_grad(BENTO_RIGHT_X + 76, BENTO_ROW1_Y + 174, 130, 40, 12, rgb(56, 189, 248), rgb(14, 116, 144), 235U);
 bento_stroke_rr(BENTO_RIGHT_X + 76, BENTO_ROW1_Y + 174, 130, 40, 12, rgb(186, 230, 253), 120U);
 {
  const char *m_cta = "OTWÓRZ";
#ifdef PD10_MUSIC_ANY_PLAYING
  if (music_radio_active()) m_cta = "RADIO";
  else if (music_spotify_active()) m_cta = "SPOTIFY";
#endif
  int cw = text_cols(m_cta) * 10;
  text(BENTO_RIGHT_X + 76 + (130 - cw) / 2, BENTO_ROW1_Y + 187, m_cta, 1, rgb(255, 255, 255));
 }
 bento_glass(BENTO_RIGHT_X + 214, BENTO_ROW1_Y + 174, 52, 40, 12, card_fill, 30U, card_brd, 54U);
 text(BENTO_RIGHT_X + 230, BENTO_ROW1_Y + 187, ">>", 1, fg);

 /* Right Row 1 Col 2: Photo Frame Tile (x=726, y=56, w=282, h=232) */
 bento_glass_elevated(BENTO_COL2_X, BENTO_ROW1_Y, BENTO_TILE_W, BENTO_TILE_H, 16,
                      card_top, card_bot, card_a, card_brd, brd_a, hi_col, hi_a);
 if (have_photo) {
#ifdef PD10_GPU_DL_H
  if (gpu_dl_active())
   gpu_dl_image_clip(GPU_IMG_PHOTO, BENTO_COL2_X + 8, BENTO_ROW1_Y + 8,
                     BENTO_TILE_W - 16, BENTO_TILE_H - 16, 10, 0xffffffffU,
                     BENTO_COL2_X + 8, BENTO_ROW1_Y + 8,
                     BENTO_COL2_X + BENTO_TILE_W - 8, BENTO_ROW1_Y + BENTO_TILE_H - 8);
  else
#endif
   ui_scale(pixels + (BENTO_ROW1_Y + 8) * W + (BENTO_COL2_X + 8), W, BENTO_TILE_W - 16, BENTO_TILE_H - 16, photo, W, H);
 } else {
  bento_photo_fallback(BENTO_COL2_X + 2, BENTO_ROW1_Y + 2, BENTO_TILE_W - 4, BENTO_TILE_H - 4, 14);
 }
 bento_pill(BENTO_COL2_X + 14, BENTO_ROW1_Y + 14, 106, 24, rgb(0, 0, 0), 130U, rgb(255, 255, 255), 40U, "RAMKA SD", rgb(255, 255, 255));
 bento_pill(BENTO_COL2_X + BENTO_TILE_W - 96, BENTO_ROW1_Y + 14, 82, 24, rgb(0, 0, 0), 130U, emerald, 80U, have_photo ? "ACTIVE" : "IDLE", emerald);
 bento_glass(BENTO_COL2_X + 12, BENTO_ROW1_Y + BENTO_TILE_H - 60, BENTO_TILE_W - 24, 48, 12,
             rgb(0, 0, 0), 152U, rgb(255, 255, 255), 36U);
 text_clip(BENTO_COL2_X + 24, BENTO_ROW1_Y + BENTO_TILE_H - 50, photo_label, 1, rgb(255, 255, 255),
           BENTO_COL2_X + 20, BENTO_ROW1_Y + BENTO_TILE_H - 54, BENTO_COL2_X + BENTO_TILE_W - 20, BENTO_ROW1_Y + BENTO_TILE_H - 30);
 text_clip(BENTO_COL2_X + 24, BENTO_ROW1_Y + BENTO_TILE_H - 32, "Dotknij: ustawienia zdjęć", 1, rgb(203, 213, 225),
           BENTO_COL2_X + 20, BENTO_ROW1_Y + BENTO_TILE_H - 36, BENTO_COL2_X + BENTO_TILE_W - 20, BENTO_ROW1_Y + BENTO_TILE_H - 14);

 /* Right Row 2 Col 1: Animated Companion + SGX531 Preview Tile (x=432, y=300, w=282, h=232) */
 {
  int music_playing = bento_eq_active();
  bento_glass_elevated(BENTO_RIGHT_X, BENTO_ROW2_Y, BENTO_TILE_W, BENTO_TILE_H, 16,
                       card_top, card_bot, card_a, card_brd, brd_a, hi_col, hi_a);
  if (BENTO_ROW2_Y + 2 < shade_h + 6) rect(BENTO_RIGHT_X + 20, BENTO_ROW2_Y + 2, 64, 3, emerald);
  else sgx_accent(BENTO_RIGHT_X + 20, BENTO_ROW2_Y + 2, 64, 3, emerald);
  text(BENTO_RIGHT_X + 16, BENTO_ROW2_Y + 16, "PD10 BUDDY", 1, fg);
  text_clip(BENTO_RIGHT_X + 144, BENTO_ROW2_Y + 16, sgx_active ? "SGX DPI" : "SGX531", 1, emerald,
            BENTO_RIGHT_X + 140, BENTO_ROW2_Y + 12, BENTO_RIGHT_X + BENTO_TILE_W - 14, BENTO_ROW2_Y + 38);
  bento_fill_rr_grad(BENTO_ANIM_X, BENTO_ANIM_Y, BENTO_ANIM_W, BENTO_ANIM_H, 12, rgb(12, 22, 42), rgb(5, 9, 20), 255U);
  bento_stroke_rr(BENTO_ANIM_X, BENTO_ANIM_Y, BENTO_ANIM_W, BENTO_ANIM_H, 12, card_brd, 48U);
  if (use_cpu_cache) {
   for (int r = 0; r < BENTO_ANIM_H; r++)
    memcpy(bento_anim_bg + r * BENTO_ANIM_W, pixels + (BENTO_ANIM_Y + r) * W + BENTO_ANIM_X, BENTO_ANIM_W * sizeof(uint16_t));
   bento_anim_bg_valid = 1;
  }
  bento_anim_character(BENTO_RIGHT_X + BENTO_TILE_W / 2, BENTO_ROW2_Y + 112, music_playing, day, sky, emerald, amber);
  text(BENTO_RIGHT_X + 16, BENTO_ROW2_Y + 198, music_playing ? "Muzyka gra!" : "Animacja live", 1, muted);
  text(BENTO_RIGHT_X + BENTO_TILE_W - 64, BENTO_ROW2_Y + 198, "GPU->", 1, sky);
 }

 /* Right Row 2 Col 2: Quick Actions Tile (x=726, y=300, w=282, h=232) */
 bento_glass_elevated(BENTO_COL2_X, BENTO_ROW2_Y, BENTO_TILE_W, BENTO_TILE_H, 16,
                      card_top, card_bot, card_a, card_brd, brd_a, hi_col, hi_a);
 if (BENTO_ROW2_Y + 2 < shade_h + 6) rect(BENTO_COL2_X + 20, BENTO_ROW2_Y + 2, 64, 3, amber);
 else sgx_accent(BENTO_COL2_X + 20, BENTO_ROW2_Y + 2, 64, 3, amber);
 text(BENTO_COL2_X + 16, BENTO_ROW2_Y + 16, "SZYBKIE AKCJE", 1, muted);
 text(BENTO_COL2_X + BENTO_TILE_W - 76, BENTO_ROW2_Y + 16, "Więcej", 1, sky);
 bento_action_tile(BENTO_QA_X0, BENTO_QA_Y0, BENTO_QA_W, BENTO_QA_H,
                   sky, 46U, sky, 120U, "Ustawienia", "Wi-Fi/OTA/GPU", fg, day ? sky : rgb(186, 230, 253));
 bento_action_tile(BENTO_QA_X0 + BENTO_QA_W + BENTO_QA_GAP, BENTO_QA_Y0, BENTO_QA_W, BENTO_QA_H,
                   card_fill, 30U, card_brd, 54U, "Kalendarz", "Pełny miesiąc", fg, muted);
 bento_action_tile(BENTO_QA_X0, BENTO_QA_Y0 + BENTO_QA_H + BENTO_QA_GAP, BENTO_QA_W, BENTO_QA_H,
                   card_fill, 30U, card_brd, 54U, "Budzik", "Alarm i czas", fg, muted);
 bento_action_tile(BENTO_QA_X0 + BENTO_QA_W + BENTO_QA_GAP, BENTO_QA_Y0 + BENTO_QA_H + BENTO_QA_GAP, BENTO_QA_W, BENTO_QA_H,
                   amber, 46U, amber, 120U, ui_daylight ? "Tryb Aurora" : "Tryb Dzień", "Motyw UI", fg, day ? amber : rgb(254, 243, 199));

 bento_dock_render(0, day, night);
 if (use_cpu_cache) {
  memcpy(bento_home_cache, pixels, sizeof bento_home_cache);
  bento_base_cache_key = base_key;
  bento_hero_cache_key = hero_key;
  bento_home_cache_valid = 1;
 }

draw_shade:
 /* Animated Pull-down Top Bar Shade (smooth slide-down / slide-up + dimmed scrim) */
 {
  int sh = sh_now;
  if (sh > 0) {
   int shade_moving = (topbar_drag_y > 0) || (topbar_anim_h != (topbar_open ? BENTO_TOP_SHADE_H : 0));
   /* Skip expensive full-screen backdrop scrim & 8-layer blur shadow during motion;
    * render full scrim + soft shadow on the final settled frame. */
   if (!shade_moving) {
    unsigned scrim_a = (unsigned)(sh * 140 / BENTO_TOP_SHADE_H);
    if (scrim_a > 140U) scrim_a = 140U;
    bento_fill_rr(0, sh, W, H - sh, 0, 0, scrim_a);
   }

   /* Slide shade inner content from top edge (anchored to bottom=sh) */
   int sy = sh - BENTO_TOP_SHADE_H;
   int scx0 = 12, scy0 = 4, scx1 = W - 12, scy1 = 4 + sh - 2;
   uint16_t shade_top = day ? rgb(248, 250, 252) : rgb(15, 25, 46);
   uint16_t shade_bot = day ? rgb(226, 234, 244) : rgb(8, 13, 25);
   if (!shade_moving) {
    bento_shadow_rr(8, 4, W - 16, sh, 20, 8, 95U);
    bento_fill_rr_grad(8, 4, W - 16, sh, 20, shade_top, shade_bot, 242U);
   } else {
    bento_fill_rr(8, 4, W - 16, sh, 16, shade_top, 245U);
   }
   bento_stroke_rr(8, 4, W - 16, sh, 20, card_brd, 110U);
   bento_hline(28, 5, W - 56, hi_col, 80U);
   sgx_accent(24, 6, 160, 3, sky);
   sgx_accent(W - 184, 6, 160, 3, emerald);

   if (sh >= 40) {
    text_clip(24, 16, stamp, 1, fg, 20, 10, 100, 38);
    text_clip(112, 16, "PANEL SZYBKIEGO DOSTĘPU & GPU", 1, muted, 108, 10, 620, 38);
    bento_pill(W - 170, 12, 146, 24, emerald, 44U, emerald, 110U, gpu_pill, emerald);
   }

   /* Sliding quick tiles (slide down smoothly with shade bottom) */
   int ty = sy + 56;
   if (ty + 92 > scy0) {
    bento_glass_clip(24, ty, 236, 92, 14, sky, 44U, sky, 108U, scx0, scy0, scx1, scy1);
    text_clip(36, ty + 18, "Wi-Fi", 1, fg, scx0, scy0, scx1, scy1);
    text_clip(36, ty + 42, wifi_data.state == W_IP ? wifi_data.ssid : "Skonfiguruj sieć", 1, muted, scx0, scy0, 252, scy1);

    bento_glass_clip(272, ty, 236, 92, 14, amber, 44U, amber, 108U, scx0, scy0, scx1, scy1);
    text_clip(284, ty + 18, ui_daylight ? "Motyw: Dzień" : "Motyw: Aurora", 1, fg, scx0, scy0, scx1, scy1);
    text_clip(284, ty + 42, "Przełącz wygląd", 1, muted, scx0, scy0, 500, scy1);

    bento_glass_clip(520, ty, 236, 92, 14, emerald, 44U, emerald, 108U, scx0, scy0, scx1, scy1);
    text_clip(532, ty + 18, "Budzik", 1, fg, scx0, scy0, scx1, scy1);
    text_clip(532, ty + 42, alarm_home_active() ? "Aktywny" : "Wyłączony", 1, muted, scx0, scy0, 748, scy1);

    bento_glass_clip(768, ty, 232, 92, 14, violet, 44U, violet, 108U, scx0, scy0, scx1, scy1);
    text_clip(780, ty + 18, "Ustawienia", 1, fg, scx0, scy0, scx1, scy1);
    text_clip(780, ty + 42, "Wi-Fi, SMB, OTA, GPU", 1, muted, scx0, scy0, 992, scy1);
   }

   /* Sliding GPU & Device Status cards (live /proc/stat + SGX/Mesa telemetry) */
   int cy = sy + 164;
   if (cy + 124 > scy0) {
    char gpu_title[96], gpu_info[128], sys_info[128];
    unsigned cpu_pct = bento_cpu_busy_pct();
    unsigned gpu_pct = sgx_live_gpu_pct();
    unsigned gpu_us = sgx_live_gpu_us();
    unsigned gpu_fr = sgx_live_gpu_frames();
    int is_mesa = sgx_live_is_mesa();
    const char *rend = sgx_live_renderer();
    uint16_t cpu_col = cpu_pct >= 80U ? amber : sky;
    uint16_t gpu_col = gpu_pct >= 80U ? amber : emerald;
    uint16_t trk = night ? rgb(26, 40, 60) : rgb(206, 218, 232);
    bento_glass_clip(24, cy, 520, 124, 14, card_fill, 180U, gpu_col, 96U, scx0, scy0, scx1, scy1);
    snprintf(gpu_title, sizeof gpu_title, "%s%.38s", is_mesa ? "Mesa: " : "", rend);
    text_clip(40, cy + 12, gpu_title, 1, is_mesa ? emerald : sky, 36, scy0, 530, scy1);
    snprintf(gpu_info, sizeof gpu_info, "Kl:%u (%u.%ums) • Ob:%u/%u",
             gpu_fr, gpu_us / 1000U, (gpu_us % 1000U) / 100U,
             sgx_count, (unsigned)PD10_RECT_MAX);
    text_clip(40, cy + 36, gpu_info, 1, muted, 36, scy0, 530, scy1);
    bento_live_meter_clip(40, cy + 62, 316, 20, "CPU", cpu_pct, cpu_col, trk, fg, scx0, scy0, scx1, scy1);
    bento_live_meter_clip(40, cy + 88, 316, 20, "GPU", gpu_pct, gpu_col, trk, fg, scx0, scy0, scx1, scy1);
    bento_glass_clip(372, cy + 72, 156, 40, 20, emerald, 74U, emerald, 170U, scx0, scy0, scx1, scy1);
    text_clip(396, cy + 85, "Test GPU ->", 1, fg, 376, scy0, 524, scy1);

    bento_glass_clip(560, cy, 440, 124, 14, card_fill, 180U, sky, 96U, scx0, scy0, scx1, scy1);
    text_clip(576, cy + 14, "Stan tabletu PD10", 1, sky, 572, scy0, 980, scy1);
    snprintf(sys_info, sizeof sys_info, "Bateria: %s • SD: %s • USB: %s", bat_pill, sd_short, usb_short);
    text_clip(576, cy + 42, sys_info, 1, fg, 572, scy0, 988, scy1);
    snprintf(sys_info, sizeof sys_info, "Wersja: %.48s • Przesuń w górę aby zwinąć", runtime_revision);
    text_clip(576, cy + 76, sys_info, 1, muted, 572, scy0, 988, scy1);
   }
   bento_fill_rr(W / 2 - 32, sh - 12, 64, 5, 2, card_brd, 190U);
   if (shade_moving && bento_on_screen && bento_prev_sh > 0 && bento_prev_sh < BENTO_TOP_SHADE_H) {
    int rows = (sh > bento_prev_sh ? sh : bento_prev_sh) + 16;
    if (rows > H) rows = H;
    ui_dirty_set(0, 0, W, rows);
   } else {
    ui_dirty_full();
   }
  } else {
   ui_dirty_full();
  }
 }
 bento_prev_sh = sh_now;
 bento_on_screen = 1;
}

__attribute__((unused)) static int bento_eq_redraw(int day) {
 if (!bento_on_screen || topbar_open || topbar_drag_y > 0) return 0;
 uint16_t sky = day ? rgb(14, 165, 233) : rgb(56, 189, 248);
 uint16_t emerald = day ? rgb(16, 185, 129) : rgb(52, 211, 153);
 bento_mini_eq(BENTO_EQ_X, BENTO_EQ_Y, BENTO_EQ_W, BENTO_EQ_H,
               bento_eq_active(), bento_cube_phase, sky, emerald);
 return 1;
}

static int bento_anim_redraw(int day, int music_playing) {
 if (!bento_on_screen || !bento_anim_bg_valid || topbar_open || topbar_anim_h > 0 || topbar_drag_y > 0) return 0;
 uint16_t sky = day ? rgb(2, 132, 199) : rgb(56, 189, 248);
 uint16_t emerald = day ? rgb(5, 150, 105) : rgb(52, 211, 153);
 uint16_t amber = day ? rgb(217, 119, 6) : rgb(251, 191, 36);
 for (int r = 0; r < BENTO_ANIM_H; r++)
  memcpy(pixels + (BENTO_ANIM_Y + r) * W + BENTO_ANIM_X, bento_anim_bg + r * BENTO_ANIM_W, BENTO_ANIM_W * sizeof(uint16_t));
 bento_anim_character(BENTO_RIGHT_X + BENTO_TILE_W / 2, BENTO_ROW2_Y + 112, music_playing, day, sky, emerald, amber);
 return 1;
}

static void bento_touch_home(int x, int y, int night, time_t now) {
 if (topbar_open) {
  if (hit(x, y, 24, 56, 236, 92)) {
   bento_topbar_set_open(0); wifi_screen = 1; wifi_page = 0; wifi_hint[0] = 0; wifi_start(W_SCAN, NULL); return;
  }
  if (hit(x, y, 272, 56, 236, 92)) { ui_daylight = !ui_daylight; return; }
  if (hit(x, y, 520, 56, 236, 92)) { bento_topbar_set_open(0); alarm_settings_open(); return; }
  if (hit(x, y, 768, 56, 232, 92)) { bento_topbar_set_open(0); settings_open(); return; }
  if (hit(x, y, 372, 236, 156, 40)) { bento_topbar_set_open(0); sgx_ui_open(); return; }
  if (y > BENTO_TOP_SHADE_H - 32) { bento_topbar_set_open(0); return; }
  return;
 }
 /* Top bar Wi-Fi pill -> Wi-Fi; rest of top bar -> pull down shade */
 if (hit(x, y, BENTO_WIFI_X, BENTO_WIFI_Y, BENTO_WIFI_W, BENTO_WIFI_H)) {
  wifi_screen = 1; wifi_page = 0; wifi_hint[0] = 0; wifi_start(W_SCAN, NULL); return;
 }
 if (y < BENTO_TOP_H) {
  bento_topbar_set_open(1); return;
 }
 /* Bottom dock (6 buttons) */
 if (y >= BENTO_DOCK_Y) {
  for (int i = 0; i < 6; i++) {
   int bx = BENTO_DOCK_X0 + i * (BENTO_DOCK_BTN_W + BENTO_DOCK_GAP);
   if (hit(x, y, bx, BENTO_DOCK_BTN_Y, BENTO_DOCK_BTN_W, BENTO_DOCK_BTN_H)) {
    if (i == 1) music_open();
    else if (i == 2) photo_settings_screen = 1;
    else if (i == 3) calendar_open(now);
    else if (i == 4) clock_open(now);
    else if (i == 5) settings_open();
    return;
   }
  }
  return;
 }
 if (night) {
  if (alarm_home_active() && hit(x, y, 180, 408, 664, 48)) alarm_settings_open();
  else if (hit(x, y, 200, 150, 624, 250)) alarm_settings_open();
  return;
 }
 /* Hero Clock / Mini-Calendar Carousel Card */
 if (hit(x, y, BENTO_LEFT_X, BENTO_ROW1_Y, BENTO_LEFT_W, BENTO_HERO_H)) {
  /* Bottom carousel indicator dots & toggle bar */
  if (y >= BENTO_ROW1_Y + BENTO_HERO_H - 32) {
   if (hero_page == 1 && x >= BENTO_LEFT_X + 270 && x < BENTO_LEFT_X + BENTO_LEFT_W) {
    calendar_open(now); return;
   }
   bento_hero_set_page(!hero_page); return;
  }
  if (hero_page == 1) {
   /* Mini-Calendar month arrows */
   if (hit(x, y, BENTO_LEFT_X + 312, BENTO_ROW1_Y + 12, 38, 38)) { calendar_step_month(-1); return; }
   if (hit(x, y, BENTO_LEFT_X + 354, BENTO_ROW1_Y + 12, 38, 38)) { calendar_step_month(1); return; }
   /* Mini-Calendar day cells -> open full-screen calendar on tapped day */
   int first_dow = calendar_dow_mon0(cal_view_year, cal_view_month, 1);
   int total_days = month_days(cal_view_year, cal_view_month);
   int gx0 = BENTO_LEFT_X + 18, gy0 = BENTO_ROW1_Y + 82;
   for (int cell = 0; cell < 42; cell++) {
    int d = cell - first_dow + 1;
    if (d < 1 || d > total_days) continue;
    int row = cell / 7, col = cell % 7;
    if (hit(x, y, gx0 + col * 53, gy0 + row * 36, 52, 33)) {
     calendar_open_view(cal_view_year, cal_view_month, d);
     return;
    }
   }
   /* Tap anywhere else on mini-calendar (header, "Pełny ->", etc.) -> full-screen calendar */
   calendar_open_view(cal_view_year, cal_view_month, cal_view_day);
   return;
  }
  /* Hero clock page -> Budzik (with Data i czas button inside) */
  alarm_settings_open(); return;
 }
 /* Hardware status strip -> Karta SD tile opens SD diagnostics, rest opens SGX lab */
 if (hit(x, y, BENTO_LEFT_X, BENTO_HW_Y, BENTO_LEFT_W, BENTO_HW_H)) {
#ifdef NANO_SD_UI_H
  if (hit(x, y, BENTO_LEFT_X + 142, BENTO_HW_Y + 42, 120, 58)) { sd_ui_open(); return; }
#endif
  sgx_ui_open(); return;
 }
 /* Music tile */
 if (hit(x, y, BENTO_RIGHT_X, BENTO_ROW1_Y, BENTO_TILE_W, BENTO_TILE_H)) {
  music_open(); return;
 }
 /* Photo frame tile */
 if (hit(x, y, BENTO_COL2_X, BENTO_ROW1_Y, BENTO_TILE_W, BENTO_TILE_H)) {
  photo_settings_screen = 1; return;
 }
 /* Animated Buddy / SGX preview tile */
 if (hit(x, y, BENTO_RIGHT_X, BENTO_ROW2_Y, BENTO_TILE_W, BENTO_TILE_H)) {
  sgx_ui_open(); return;
 }
 /* Quick actions 2x2 */
 if (hit(x, y, BENTO_QA_X0, BENTO_QA_Y0, BENTO_QA_W, BENTO_QA_H)) {
  settings_open(); return;
 }
 if (hit(x, y, BENTO_QA_X0 + BENTO_QA_W + BENTO_QA_GAP, BENTO_QA_Y0, BENTO_QA_W, BENTO_QA_H)) {
  calendar_open(now); return;
 }
 if (hit(x, y, BENTO_QA_X0, BENTO_QA_Y0 + BENTO_QA_H + BENTO_QA_GAP, BENTO_QA_W, BENTO_QA_H)) {
  alarm_settings_open(); return;
 }
 if (hit(x, y, BENTO_QA_X0 + BENTO_QA_W + BENTO_QA_GAP, BENTO_QA_Y0 + BENTO_QA_H + BENTO_QA_GAP, BENTO_QA_W, BENTO_QA_H)) {
  ui_daylight = !ui_daylight; return;
 }
}

#endif
