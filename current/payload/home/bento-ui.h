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
 bento_fill_rr(x, y, w, h, 8, rgb(8, 16, 28), 115);
 for (int i = 0; i < bars; i++) {
  unsigned v = active ? (((phase * 7U + (unsigned)i * 19U) % 100U) + 18U) : (18U + (unsigned)((i * 11) % 34));
  if (v > 100U) v = 100U;
  int bh = (int)((unsigned)(h - 10) * v / 100U);
  if (bh < 4) bh = 4;
  int bx = x + i * (bw + gap);
  int by = y + h - 5 - bh;
  uint16_t c = (i % 3 == 0) ? fg_hi : fg_lo;
  bento_fill_rr(bx, by, bw, bh, 2, c, 235);
 }
}

static void bento_photo_fallback(int x, int y, int w, int h, int r) {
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

static unsigned bento_cube_phase;
static uint64_t bento_cube_next_ms;
static int topbar_open, topbar_drag_y;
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

static void bento_render_home(time_t now, int night, int preview_mode) {
 struct tm t;
 char stamp[64], date[64], alarm_line[96], wifi_pill[48], bat_pill[32];
 char sd_short[24], usb_short[24], gpu_pill[32];
 localtime_r(&now, &t);
 int day = !night && ui_daylight;
 int valid = clock_valid(now), snoozed = !strncmp(net_alarm, "ALARM SNOOZED", 13);

 bento_background(night, day);
 if (!valid) { strcpy(stamp, "--:--"); strcpy(date, "Dotknij aby ustawić czas"); }
 else {
  strftime(stamp, sizeof stamp, "%H:%M", &t);
  strftime(date, sizeof date, "%a • %d %b %Y", &t);
  if (clock_estimated) snprintf(date, sizeof date, "SZACOWANY • USTAW ZEGAR");
 }

 uint16_t card_fill = day ? rgb(255, 255, 255) : night ? rgb(9, 9, 11) : rgb(15, 23, 42);
 unsigned card_a = day ? 186U : night ? 202U : 148U;
 uint16_t card_brd = day ? rgb(15, 23, 42) : night ? rgb(251, 146, 60) : rgb(148, 163, 184);
 unsigned brd_a = day ? 32U : night ? 60U : 62U;
 uint16_t fg = day ? rgb(15, 23, 42) : night ? rgb(251, 191, 126) : rgb(241, 245, 249);
 uint16_t muted = day ? rgb(71, 85, 105) : night ? rgb(180, 125, 80) : rgb(161, 187, 203);
 uint16_t emerald = day ? rgb(5, 150, 105) : rgb(52, 211, 153);
 uint16_t sky = day ? rgb(2, 132, 199) : rgb(56, 189, 248);
 uint16_t amber = day ? rgb(217, 119, 6) : rgb(251, 191, 36);
 uint16_t violet = day ? rgb(109, 40, 217) : rgb(196, 181, 253);

 /* Top Status Bar (h=44); leave right edge unoccluded when showing a photo */
 if (!(!night && have_photo)) {
  bento_fill_rr(0, 0, W, BENTO_TOP_H, 0, day ? rgb(248, 250, 252) : rgb(9, 14, 26), day ? 210U : 185U);
  bento_hline(0, BENTO_TOP_H - 1, W, card_brd, day ? 36U : 40U);
  bento_fill_rr(W / 2 - 24, 38, 48, 4, 2, card_brd, 150U);
 } else {
  bento_fill_rr(0, 0, 504, BENTO_TOP_H, 12, day ? rgb(248, 250, 252) : rgb(9, 14, 26), 196U);
 }
 text_clip(20, 14, stamp, 1, fg, 16, 6, 82, 38);
 snprintf(gpu_pill, sizeof gpu_pill, "%s",
          sgx_active ? "SGX531 • DPI" : sgx_wall_visible ? "SGX531 • BG" : "SGX531 • CPU");
 bento_pill(88, 10, 152, 24, emerald, day ? 38U : 52U, emerald, 96U, gpu_pill, emerald);
 snprintf(wifi_pill, sizeof wifi_pill, "%s",
          wifi_data.state == W_IP ? "Wi-Fi: OK" : "Wi-Fi: Ustaw");
 bento_pill(BENTO_WIFI_X, BENTO_WIFI_Y, BENTO_WIFI_W, BENTO_WIFI_H,
            sky, day ? 34U : 46U, sky, 88U, wifi_pill, day ? sky : rgb(186, 230, 253));
 if (battery.pct >= 0 && battery.mv >= 0)
  snprintf(bat_pill, sizeof bat_pill, "%d%% %d.%02dV", battery.pct, battery.mv / 1000, (battery.mv % 1000) / 10);
 else
  snprintf(bat_pill, sizeof bat_pill, "%s", battery.external == 1 ? "AC" : "BAT --");
 text_clip(584, 15, sd_label, 1, muted, 512, 8, 840, 36);
 bento_glass(856, 10, 148, 24, 12, card_fill, day ? 120U : 42U, card_brd, 55U);
 bento_dot(872, 22, 4, battery.external == 1 ? sky : emerald);
 text_clip(884, 15, bat_pill, 1, fg, 880, 11, 998, 34);

 if (night) {
  bento_glass(40, 68, W - 80, 444, 24, card_fill, 210U, card_brd, 72U);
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

 /* Left Column: Hero Clock Card (x=16, y=56, w=404, h=350) */
 bento_glass(BENTO_LEFT_X, BENTO_ROW1_Y, BENTO_LEFT_W, BENTO_HERO_H, 16, card_fill, card_a, card_brd, brd_a);
 text_clip(BENTO_LEFT_X + 20, BENTO_ROW1_Y + 22, date, 1, muted,
           BENTO_LEFT_X + 16, BENTO_ROW1_Y + 14, BENTO_ALARM_X - 8, BENTO_ROW1_Y + 44);
 if (alarm_home_badge(alarm_line, sizeof alarm_line, snoozed))
  bento_pill(BENTO_ALARM_X, BENTO_ALARM_Y, BENTO_ALARM_W, BENTO_ALARM_H,
             amber, 44U, amber, 90U, alarm_line, day ? amber : rgb(254, 243, 199));
 else
  bento_pill(BENTO_ALARM_X + 34, BENTO_ALARM_Y, BENTO_ALARM_W - 34, BENTO_ALARM_H,
             card_fill, 28U, card_brd, 48U, "Budzik: brak", muted);
 /* Hero clock: 5 glyphs at scale=7 (350x119) centered in 404px card, above weather (y=260) */
 text_clip(BENTO_LEFT_X + (BENTO_LEFT_W - 350) / 2, BENTO_ROW1_Y + 64, stamp, 7, fg,
           BENTO_LEFT_X + 12, BENTO_ROW1_Y + 54, BENTO_LEFT_X + BENTO_LEFT_W - 12, BENTO_ROW1_Y + 196);
 /* Hero Clock Card: top GPU-composited accent strip */
 sgx_accent(BENTO_LEFT_X + 24, BENTO_ROW1_Y + 2, 120, 3, sky);
 /* Real weather line inside Hero card */
 {
  const char *wdesc = weather_view, *wsp = strchr(weather_view, ' ');
  if (weather_code >= 0 && wsp && (size_t)(wsp - weather_view) < 32) {
   char temp[32];
   size_t tn = (size_t)(wsp - weather_view);
   memcpy(temp, weather_view, tn);
   temp[tn] = 0;
   /* icon_circle clamps to x=[610,958),y=[108,290), so draw clean mini weather glyph here */
   bento_dot(BENTO_LEFT_X + 34, BENTO_ROW1_Y + 216, 8, rgb(251, 191, 36));
   text_clip(BENTO_LEFT_X + 52, BENTO_ROW1_Y + 204, temp, 2, fg,
             BENTO_LEFT_X + 48, BENTO_ROW1_Y + 200, BENTO_LEFT_X + 220, BENTO_ROW1_Y + 240);
   text_clip(BENTO_LEFT_X + 222, BENTO_ROW1_Y + 212, wsp + 1, 1, muted,
             BENTO_LEFT_X + 218, BENTO_ROW1_Y + 206, BENTO_LEFT_X + BENTO_LEFT_W - 16, BENTO_ROW1_Y + 236);
  } else {
   text_clip(BENTO_LEFT_X + 22, BENTO_ROW1_Y + 212, wdesc, 1, muted,
             BENTO_LEFT_X + 16, BENTO_ROW1_Y + 206, BENTO_LEFT_X + BENTO_LEFT_W - 16, BENTO_ROW1_Y + 236);
  }
 }
 /* Real calendar event wrapped inside Hero card (max 3 lines) */
 bento_hline(BENTO_LEFT_X + 20, BENTO_ROW1_Y + 242, BENTO_LEFT_W - 40, card_brd, 36U);
 calendar_lines = text_wrap_clip(BENTO_LEFT_X + 22, BENTO_ROW1_Y + 250, net_agenda, 1, fg, 35, 3,
                                 BENTO_LEFT_X + 20, BENTO_ROW1_Y + 246,
                                 BENTO_LEFT_X + BENTO_LEFT_W - 20, BENTO_ROW1_Y + 306);
 bento_hline(BENTO_LEFT_X + 20, BENTO_ROW1_Y + 312, BENTO_LEFT_W - 40, card_brd, 36U);
 text_clip(BENTO_LEFT_X + 22, BENTO_ROW1_Y + 322, "Klik: Budzik | Przesuń <->: Kalendarz", 1, muted,
           BENTO_LEFT_X + 16, BENTO_ROW1_Y + 316, BENTO_LEFT_X + BENTO_LEFT_W - 44, BENTO_ROW1_Y + 344);
 text(BENTO_LEFT_X + BENTO_LEFT_W - 34, BENTO_ROW1_Y + 322, "->", 1, fg);

 /* Left Bottom: Quick Hardware Status Strip (x=16, y=418, w=404, h=114) */
 bento_glass(BENTO_LEFT_X, BENTO_HW_Y, BENTO_LEFT_W, BENTO_HW_H, 16, card_fill, card_a, card_brd, brd_a);
 text_clip(BENTO_LEFT_X + 16, BENTO_HW_Y + 14, "Silnik SGX531 + Hardware", 1, fg,
           BENTO_LEFT_X + 12, BENTO_HW_Y + 10, BENTO_LEFT_X + 272, BENTO_HW_Y + 36);
 text_clip(BENTO_LEFT_X + 280, BENTO_HW_Y + 14,
           preview_mode ? "HOST PREVIEW" : sgx_wall_visible ? "GPU BG OK" : "CPU FB",
           1, emerald, BENTO_LEFT_X + 276, BENTO_HW_Y + 10, BENTO_LEFT_X + BENTO_LEFT_W - 14, BENTO_HW_Y + 36);
 snprintf(sd_short, sizeof sd_short, "%s", strstr(sd_label, "CARD") ? "OK" : "WAIT");
 snprintf(usb_short, sizeof usb_short, "%s", strstr(usb_label, "CONNECTED") ? "HOST" : strstr(usb_label, "SD") ? "MSC" : "CHG");
 const char *hw_k[3] = {"GPU BIF", "Karta SD", "USB"};
 const char *hw_v[3] = {sgx_wall_visible || sgx_active ? "SGX OK" : "CPU", sd_short, usb_short};
 uint16_t hw_c[3] = {emerald, sky, violet};
 for (int i = 0; i < 3; i++) {
  int mx = BENTO_LEFT_X + 14 + i * 128;
  bento_fill_rr(mx, BENTO_HW_Y + 42, 120, 58, 8, day ? rgb(15, 23, 42) : rgb(255, 255, 255), 16U);
  text_clip(mx + 12, BENTO_HW_Y + 50, hw_k[i], 1, muted, mx + 6, BENTO_HW_Y + 46, mx + 114, BENTO_HW_Y + 70);
  text_clip(mx + 12, BENTO_HW_Y + 74, hw_v[i], 1, hw_c[i], mx + 6, BENTO_HW_Y + 68, mx + 114, BENTO_HW_Y + 96);
 }

 /* Right Row 1 Col 1: Music Mini Tile (x=432, y=56, w=282, h=232) */
 bento_glass(BENTO_RIGHT_X, BENTO_ROW1_Y, BENTO_TILE_W, BENTO_TILE_H, 16, card_fill, card_a, card_brd, brd_a);
 sgx_accent(BENTO_RIGHT_X + 20, BENTO_ROW1_Y + 2, 64, 3, sky);
 text(BENTO_RIGHT_X + 16, BENTO_ROW1_Y + 16, "MUZYKA", 1, muted);
 text(BENTO_RIGHT_X + BENTO_TILE_W - 76, BENTO_ROW1_Y + 16, "Otwórz", 1, sky);
 text_wrap_clip(BENTO_RIGHT_X + 16, BENTO_ROW1_Y + 46, music_status, 1, fg, 24, 2,
                BENTO_RIGHT_X + 14, BENTO_ROW1_Y + 42, BENTO_RIGHT_X + BENTO_TILE_W - 14, BENTO_ROW1_Y + 86);
 bento_mini_eq(BENTO_RIGHT_X + 16, BENTO_ROW1_Y + 96, BENTO_TILE_W - 32, 62,
               strstr(music_status, "PLAY") != NULL || strstr(music_status, "Play") != NULL,
               (unsigned)now, sky, emerald);
 bento_glass(BENTO_RIGHT_X + 16, BENTO_ROW1_Y + 174, 52, 40, 12, card_fill, 30U, card_brd, 50U);
 text(BENTO_RIGHT_X + 32, BENTO_ROW1_Y + 187, "<<", 1, fg);
 bento_glass(BENTO_RIGHT_X + 76, BENTO_ROW1_Y + 174, 130, 40, 12, sky, 210U, sky, 255U);
 text(BENTO_RIGHT_X + 112, BENTO_ROW1_Y + 187, "OTWÓRZ", 1, rgb(255, 255, 255));
 bento_glass(BENTO_RIGHT_X + 214, BENTO_ROW1_Y + 174, 52, 40, 12, card_fill, 30U, card_brd, 50U);
 text(BENTO_RIGHT_X + 230, BENTO_ROW1_Y + 187, ">>", 1, fg);

 /* Right Row 1 Col 2: Photo Frame Tile (x=726, y=56, w=282, h=232) */
 bento_glass(BENTO_COL2_X, BENTO_ROW1_Y, BENTO_TILE_W, BENTO_TILE_H, 16, card_fill, card_a, card_brd, brd_a);
 if (have_photo) ui_scale(pixels + (BENTO_ROW1_Y + 8) * W + (BENTO_COL2_X + 8), W, BENTO_TILE_W - 16, BENTO_TILE_H - 16, photo, W, H);
 else bento_photo_fallback(BENTO_COL2_X + 2, BENTO_ROW1_Y + 2, BENTO_TILE_W - 4, BENTO_TILE_H - 4, 14);
 bento_pill(BENTO_COL2_X + 14, BENTO_ROW1_Y + 14, 106, 24, rgb(0, 0, 0), 130U, rgb(255, 255, 255), 40U, "RAMKA SD", rgb(255, 255, 255));
 bento_pill(BENTO_COL2_X + BENTO_TILE_W - 96, BENTO_ROW1_Y + 14, 82, 24, rgb(0, 0, 0), 130U, emerald, 80U, have_photo ? "ACTIVE" : "IDLE", emerald);
 bento_glass(BENTO_COL2_X + 12, BENTO_ROW1_Y + BENTO_TILE_H - 60, BENTO_TILE_W - 24, 48, 12,
             rgb(0, 0, 0), 145U, rgb(255, 255, 255), 32U);
 text_clip(BENTO_COL2_X + 24, BENTO_ROW1_Y + BENTO_TILE_H - 50, photo_label, 1, rgb(255, 255, 255),
           BENTO_COL2_X + 20, BENTO_ROW1_Y + BENTO_TILE_H - 54, BENTO_COL2_X + BENTO_TILE_W - 20, BENTO_ROW1_Y + BENTO_TILE_H - 30);
 text_clip(BENTO_COL2_X + 24, BENTO_ROW1_Y + BENTO_TILE_H - 32, "Dotknij: ustawienia zdjęć", 1, rgb(203, 213, 225),
           BENTO_COL2_X + 20, BENTO_ROW1_Y + BENTO_TILE_H - 36, BENTO_COL2_X + BENTO_TILE_W - 20, BENTO_ROW1_Y + BENTO_TILE_H - 14);

 /* Right Row 2 Col 1: Animated Companion + SGX531 Preview Tile (x=432, y=300, w=282, h=232) */
 {
  int music_playing = strstr(music_status, "PLAY") != NULL || strstr(music_status, "Play") != NULL;
  bento_glass(BENTO_RIGHT_X, BENTO_ROW2_Y, BENTO_TILE_W, BENTO_TILE_H, 16, card_fill, card_a, card_brd, brd_a);
  sgx_accent(BENTO_RIGHT_X + 20, BENTO_ROW2_Y + 2, 64, 3, emerald);
  text(BENTO_RIGHT_X + 16, BENTO_ROW2_Y + 16, "PD10 BUDDY", 1, fg);
  text_clip(BENTO_RIGHT_X + 144, BENTO_ROW2_Y + 16, sgx_active ? "SGX DPI" : "SGX531", 1, emerald,
            BENTO_RIGHT_X + 140, BENTO_ROW2_Y + 12, BENTO_RIGHT_X + BENTO_TILE_W - 14, BENTO_ROW2_Y + 38);
  bento_fill_rr(BENTO_ANIM_X, BENTO_ANIM_Y, BENTO_ANIM_W, BENTO_ANIM_H, 12, rgb(7, 13, 26), 190U);
  for (int r = 0; r < BENTO_ANIM_H; r++)
   memcpy(bento_anim_bg + r * BENTO_ANIM_W, pixels + (BENTO_ANIM_Y + r) * W + BENTO_ANIM_X, BENTO_ANIM_W * sizeof(uint16_t));
  bento_anim_bg_valid = 1;
  bento_anim_character(BENTO_RIGHT_X + BENTO_TILE_W / 2, BENTO_ROW2_Y + 112, music_playing, day, sky, emerald, amber);
  text(BENTO_RIGHT_X + 16, BENTO_ROW2_Y + 198, music_playing ? "Muzyka gra!" : "Animacja live", 1, muted);
  text(BENTO_RIGHT_X + BENTO_TILE_W - 64, BENTO_ROW2_Y + 198, "GPU->", 1, sky);
 }

 /* Right Row 2 Col 2: Quick Actions Tile (x=726, y=300, w=282, h=232) */
 bento_glass(BENTO_COL2_X, BENTO_ROW2_Y, BENTO_TILE_W, BENTO_TILE_H, 16, card_fill, card_a, card_brd, brd_a);
 sgx_accent(BENTO_COL2_X + 20, BENTO_ROW2_Y + 2, 64, 3, amber);
 text(BENTO_COL2_X + 16, BENTO_ROW2_Y + 16, "SZYBKIE AKCJE", 1, muted);
 text(BENTO_COL2_X + BENTO_TILE_W - 76, BENTO_ROW2_Y + 16, "Więcej", 1, sky);
 bento_action_tile(BENTO_QA_X0, BENTO_QA_Y0, BENTO_QA_W, BENTO_QA_H,
                   sky, 42U, sky, 110U, "Ustawienia", "Wi-Fi/OTA/GPU", fg, day ? sky : rgb(186, 230, 253));
 bento_action_tile(BENTO_QA_X0 + BENTO_QA_W + BENTO_QA_GAP, BENTO_QA_Y0, BENTO_QA_W, BENTO_QA_H,
                   card_fill, 28U, card_brd, 48U, "Kalendarz", "Pełny miesiąc", fg, muted);
 bento_action_tile(BENTO_QA_X0, BENTO_QA_Y0 + BENTO_QA_H + BENTO_QA_GAP, BENTO_QA_W, BENTO_QA_H,
                   card_fill, 28U, card_brd, 48U, "Budzik", "Alarm i czas", fg, muted);
 bento_action_tile(BENTO_QA_X0 + BENTO_QA_W + BENTO_QA_GAP, BENTO_QA_Y0 + BENTO_QA_H + BENTO_QA_GAP, BENTO_QA_W, BENTO_QA_H,
                   amber, 42U, amber, 110U, ui_daylight ? "Tryb Aurora" : "Tryb Dzień", "Motyw UI", fg, day ? amber : rgb(254, 243, 199));

 bento_dock_render(0, day, night);

 /* Pull-down Top Bar Shade (drag down or tap top bar) */
 if (topbar_open || topbar_drag_y > BENTO_TOP_H) {
  int sh = topbar_open ? BENTO_TOP_SHADE_H : topbar_drag_y;
  if (sh < BENTO_TOP_H) sh = BENTO_TOP_H;
  if (sh > BENTO_TOP_SHADE_H) sh = BENTO_TOP_SHADE_H;
  uint16_t shade_bg = day ? rgb(241, 245, 249) : rgb(10, 17, 32);
  bento_glass(8, 4, W - 16, sh, 20, shade_bg, 236U, card_brd, 96U);
  sgx_accent(24, 6, 160, 3, sky);
  sgx_accent(W - 184, 6, 160, 3, emerald);
  text_clip(24, 16, stamp, 1, fg, 20, 10, 100, 38);
  text_clip(112, 16, "PANEL SZYBKIEGO DOSTĘPU & GPU", 1, muted, 108, 10, 620, 38);
  bento_pill(W - 170, 12, 146, 24, emerald, 44U, emerald, 110U, gpu_pill, emerald);

  if (sh >= 165) {
   bento_action_tile(24, 56, 236, 92, sky, 38U, sky, 96U, "Wi-Fi", wifi_data.state == W_IP ? wifi_data.ssid : "Skonfiguruj sieć", fg, muted);
   bento_action_tile(272, 56, 236, 92, amber, 38U, amber, 96U, ui_daylight ? "Motyw: Dzień" : "Motyw: Aurora", "Przełącz wygląd", fg, muted);
   bento_action_tile(520, 56, 236, 92, emerald, 38U, emerald, 96U, "Budzik", alarm_home_active() ? "Aktywny" : "Wyłączony", fg, muted);
   bento_action_tile(768, 56, 232, 92, violet, 38U, violet, 96U, "Ustawienia", "Wi-Fi, SMB, OTA, GPU", fg, muted);
  }
  if (sh >= 295) {
   char gpu_info[128], sys_info[128];
   bento_glass(24, 164, 520, 124, 14, card_fill, 175U, emerald, 86U);
   text_clip(40, 178, "Kompozytor GPU SGX531", 1, emerald, 36, 172, 360, 202);
   snprintf(gpu_info, sizeof gpu_info, "%s • Obiekty GPU: %u / %u",
            sgx_active ? "SGX531 DPI" : sgx_wall_visible ? "SGX531 BG" : "CPU FB",
            sgx_count, (unsigned)PD10_RECT_MAX);
   text_clip(40, 204, gpu_info, 1, fg, 36, 198, 530, 226);
   bento_mini_eq(40, 236, 316, 40, sgx_active || sgx_wall_visible || !preview_mode, (unsigned)now, sky, emerald);
   bento_pill(372, 236, 156, 40, emerald, 64U, emerald, 160U, "Test GPU ->", fg);

   bento_glass(560, 164, 440, 124, 14, card_fill, 175U, sky, 86U);
   text_clip(576, 178, "Stan tabletu PD10", 1, sky, 572, 172, 980, 202);
   snprintf(sys_info, sizeof sys_info, "Bateria: %s • SD: %s • USB: %s", bat_pill, sd_short, usb_short);
   text_clip(576, 206, sys_info, 1, fg, 572, 200, 988, 230);
   snprintf(sys_info, sizeof sys_info, "Wersja: %s • Kliknij na dole aby zwinąć", runtime_revision);
   text_clip(576, 240, sys_info, 1, muted, 572, 234, 988, 266);
  }
  bento_fill_rr(W / 2 - 28, sh - 14, 56, 5, 2, card_brd, 170U);
 }
}

static int bento_anim_redraw(int day, int music_playing) {
 if (!bento_anim_bg_valid || topbar_open || topbar_drag_y > BENTO_TOP_H) return 0;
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
   topbar_open = 0; wifi_screen = 1; wifi_page = 0; wifi_hint[0] = 0; wifi_start(W_SCAN, NULL); return;
  }
  if (hit(x, y, 272, 56, 236, 92)) { ui_daylight = !ui_daylight; return; }
  if (hit(x, y, 520, 56, 236, 92)) { topbar_open = 0; alarm_settings_open(); return; }
  if (hit(x, y, 768, 56, 232, 92)) { topbar_open = 0; settings_open(); return; }
  if (hit(x, y, 372, 236, 156, 40)) { topbar_open = 0; sgx_ui_open(); return; }
  if (y > BENTO_TOP_SHADE_H - 32) { topbar_open = 0; return; }
  return;
 }
 /* Top bar Wi-Fi pill -> Wi-Fi; rest of top bar -> pull down shade */
 if (hit(x, y, BENTO_WIFI_X, BENTO_WIFI_Y, BENTO_WIFI_W, BENTO_WIFI_H)) {
  wifi_screen = 1; wifi_page = 0; wifi_hint[0] = 0; wifi_start(W_SCAN, NULL); return;
 }
 if (y < BENTO_TOP_H) {
  topbar_open = 1; return;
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
 /* Hero clock card -> Budzik (with Data i czas button inside) */
 if (hit(x, y, BENTO_LEFT_X, BENTO_ROW1_Y, BENTO_LEFT_W, BENTO_HERO_H)) {
  alarm_settings_open(); return;
 }
 /* Hardware status strip -> SGX lab */
 if (hit(x, y, BENTO_LEFT_X, BENTO_HW_Y, BENTO_LEFT_W, BENTO_HW_H)) {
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
