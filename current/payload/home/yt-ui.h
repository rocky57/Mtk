#ifndef PD10_YT_UI_H
#define PD10_YT_UI_H

/* Fullscreen YouTube Cinema UI (desktop_page == 1), Netflix / Smart-TV dark aesthetic. */

static int desktop_page; /* -1 = Home Assistant, 0 = Home, 1 = YouTube */

struct yt_item {
 char title[72];
 char channel[48];
 char url[128];
};

static char yt_query[192] = "";
static char yt_status[192] = "Wpisz frazę w pasek wyszukiwania lub wybierz kategorię.";
static char yt_title[192] = "";
static int yt_playing;
static int yt_keyboard;
static int yt_kb_mode; /* 0 = abc, 2 = 123/# */
static int yt_vcodec_ready = -1;
static int yt_progress = 32;
static int yt_selected = -1;
static int yt_has_results;
static struct yt_item yt_list[4];
static int yt_list_count;

static void yt_check_vcodec(void) {
 if (yt_vcodec_ready >= 0) return;
 struct stat st;
 yt_vcodec_ready = (stat("/dev/pd10-vcodec", &st) == 0) ? 1 : 0;
}

static void yt_write_request(const char *cmd, const char *arg) {
 /* Write pending status atomically first so yt_poll_status() doesn't re-read stale status. */
 FILE *sf = fopen("/run/pd10/yt-status.tmp", "wb");
 if (sf) {
  fprintf(sf, "%s\n", yt_status);
  fclose(sf);
  (void)rename("/run/pd10/yt-status.tmp", "/run/pd10/yt-status.txt");
 }
 FILE *f = fopen("/run/pd10/yt-request.tmp", "wb");
 if (!f) {
  snprintf(yt_status, sizeof yt_status, "Błąd zapisu /run/pd10/yt-request.txt");
  return;
 }
 fprintf(f, "%s\n%s\n", cmd, arg ? arg : "");
 fclose(f);
 if (rename("/run/pd10/yt-request.tmp", "/run/pd10/yt-request.txt") != 0)
  snprintf(yt_status, sizeof yt_status, "Błąd rename /run/pd10/yt-request.txt");
}

static void yt_poll_status(void) {
 FILE *f = fopen("/run/pd10/yt-status.txt", "rb");
 if (f) {
  char buf[256];
  if (fgets(buf, sizeof buf, f)) {
   size_t n = strlen(buf);
   while (n && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) buf[--n] = 0;
   if (buf[0]) snprintf(yt_status, sizeof yt_status, "%.191s", buf);
  }
  if (fgets(buf, sizeof buf, f)) {
   size_t n = strlen(buf);
   while (n && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) buf[--n] = 0;
   if (buf[0]) snprintf(yt_title, sizeof yt_title, "%.191s", buf);
  }
  fclose(f);
 }
 FILE *rf = fopen("/run/pd10/yt-results.txt", "rb");
 if (rf) {
  char line[256];
  int idx = 0;
  while (idx < 4 && fgets(line, sizeof line, rf)) {
   size_t n = strlen(line);
   while (n && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = 0;
   char *p1 = strchr(line, '|');
   char *p2 = p1 ? strchr(p1 + 1, '|') : NULL;
   if (!p1 || !p2) continue;
   *p1++ = 0;
   *p2++ = 0;
   snprintf(yt_list[idx].title, sizeof yt_list[idx].title, "%.71s", line);
   snprintf(yt_list[idx].channel, sizeof yt_list[idx].channel, "%.47s", p1);
   snprintf(yt_list[idx].url, sizeof yt_list[idx].url, "%.127s", p2);
   idx++;
  }
  if (idx > 0) {
   yt_list_count = idx;
   yt_has_results = 1;
   if (yt_selected < 0 || yt_selected >= yt_list_count) yt_selected = 0;
  } else {
   yt_list_count = 0;
   yt_has_results = 0;
   yt_selected = -1;
  }
  fclose(rf);
 } else {
  yt_list_count = 0;
  yt_has_results = 0;
  yt_selected = -1;
 }
}

static void yt_draw_play_glyph(int cx, int cy, int size, int playing, uint16_t col) {
 if (playing) {
  int w = size / 2;
  if (w < 4) w = 4;
  bento_fill_rr(cx - w - 2, cy - size, w, size * 2, 2, col, 255U);
  bento_fill_rr(cx + 2, cy - size, w, size * 2, 2, col, 255U);
 } else {
  for (int dy = -size; dy <= size; dy++) {
   int w = (size * 3 / 2) - (abs(dy) * (size * 3 / 2)) / (size + 1);
   if (w > 0) bento_fill_rr(cx - size / 2, cy + dy, w, 1, 0, col, 255U);
  }
 }
}

static void yt_draw_logo(int x, int y) {
 bento_fill_rr(x, y, 38, 26, 7, rgb(229, 9, 20), 255U);
 yt_draw_play_glyph(x + 19, y + 13, 6, 0, rgb(255, 255, 255));
}

static void yt_draw_loupe(int cx, int cy, uint16_t col) {
 bento_dot(cx, cy, 6, col);
 bento_dot(cx, cy, 3, rgb(18, 20, 28));
 bento_fill_rr(cx + 4, cy + 4, 5, 2, 1, col, 255U);
}

static void yt_cinema_bg(void) {
 for (int y = 0; y < H; y++) {
  unsigned r = 8U + (unsigned)(y * 5 / H);
  unsigned g = 9U + (unsigned)(y * 6 / H);
  unsigned b = 13U + (unsigned)(y * 10 / H);
  uint16_t rowc = rgb(r, g, b);
  uint16_t *dst = pixels + y * W;
  for (int x = 0; x < W; x++) dst[x] = rowc;
 }
}

/* Draw decoded 1024x600 P6 PPM into [sx, sy, sw, sh] with optional Netflix cinema vignette. */
static int yt_draw_ppm_box(const char *ppm_path, int sx, int sy, int sw, int sh, int hero_vignette) {
 FILE *f = fopen(ppm_path, "rb");
 if (!f) return 0;
 char hdr[16];
 if (fread(hdr, 1, 15, f) != 15 || memcmp(hdr, "P6\n1024 600\n255", 15) != 0) {
  fclose(f);
  return 0;
 }
 if (fgetc(f) != '\n') { fclose(f); return 0; }
 long data_start = ftell(f);
 unsigned char row[W * 3];
 for (int dy = 0; dy < sh; dy++) {
  int py = sy + dy;
  if (py < 0 || py >= H) continue;
  int src_y = (dy * H) / sh;
  if (fseek(f, data_start + (long)src_y * (long)(W * 3), SEEK_SET) != 0) break;
  if (fread(row, 1, sizeof row, f) != sizeof row) break;
  uint16_t *dst = pixels + py * W + sx;
  unsigned y_keep = 255U;
  if (hero_vignette && dy > sh * 62 / 100) {
   unsigned t = (unsigned)((dy - sh * 62 / 100) * 180 / (sh - sh * 62 / 100 + 1));
   y_keep = t < 200U ? (255U - t) : 55U;
  } else if (!hero_vignette && dy > sh * 72 / 100) {
   y_keep = 165U;
  }
  for (int dx = 0; dx < sw; dx++) {
   int px = sx + dx;
   if (px < 0 || px >= W) continue;
   int src_x = (dx * W) / sw;
   unsigned r = row[src_x * 3], g = row[src_x * 3 + 1], b = row[src_x * 3 + 2];
   unsigned keep = y_keep;
   if (hero_vignette) {
    /* Netflix left-to-right billboard fade: deep obsidian on left, vibrant artwork on right */
    if (dx < sw * 30 / 100) {
     keep = (keep * 32U) / 255U;
    } else if (dx < sw * 64 / 100) {
     unsigned ramp = 32U + (unsigned)((dx - sw * 30 / 100) * 223 / (sw * 34 / 100 + 1));
     keep = (keep * ramp) / 255U;
    }
    r = (r * keep + 10U * (255U - keep)) / 255U;
    g = (g * keep + 11U * (255U - keep)) / 255U;
    b = (b * keep + 16U * (255U - keep)) / 255U;
   } else if (keep < 255U) {
    r = (r * keep) / 255U;
    g = (g * keep) / 255U;
    b = (b * keep) / 255U;
   }
   dst[dx] = rgb(r, g, b);
  }
 }
 fclose(f);
 return 1;
}

static void yt_extract_badge(const char *channel, char *out, size_t cap) {
 const char *dot = strstr(channel, "•");
 if (dot) {
  dot += strlen("•");
  while (*dot == ' ') dot++;
  if (*dot) { snprintf(out, cap, "%.15s", dot); return; }
 }
 snprintf(out, cap, "HD");
}

static void yt_trigger_search(const char *q) {
 if (!q || !q[0]) { yt_keyboard = 1; return; }
 yt_list_count = 0;
 yt_has_results = 0;
 yt_selected = -1;
 yt_title[0] = 0;
 (void)unlink("/run/pd10/yt-results.txt");
 snprintf(yt_query, sizeof yt_query, "%.191s", q);
 snprintf(yt_status, sizeof yt_status, "Szukanie na YouTube: %.140s...", q);
 yt_write_request("search", q);
 yt_keyboard = 0;
}

static void yt_ui_render(void) {
 uint16_t white = rgb(246, 248, 252), muted = rgb(156, 163, 175);
 uint16_t crimson = rgb(229, 9, 20), mint = rgb(52, 211, 153), dark = rgb(12, 14, 20);
 yt_check_vcodec();
 yt_poll_status();
 yt_cinema_bg();

 /* Translucent Netflix Cinema Top Navigation Bar */
 bento_fill_rr(0, 0, W, 58, 0, rgb(8, 9, 14), 235U);
 bento_hline(0, 57, W, rgb(255, 255, 255), 24U);

 /* Back to Home */
 bento_fill_rr(16, 10, 102, 38, 19, rgb(24, 27, 38), 245U);
 bento_stroke_rr(16, 10, 102, 38, 19, rgb(255, 255, 255), 34U);
 text(30, 21, "← PULPIT", 1, white);

 /* Brand Wordmark */
 yt_draw_logo(130, 16);
 text(176, 19, "YOUTUBE", 2, white);

 /* Sleek Search Pill */
 bento_fill_rr(312, 10, 344, 38, 19, rgb(20, 23, 33), 255U);
 bento_stroke_rr(312, 10, 344, 38, 19, yt_keyboard ? crimson : rgb(255, 255, 255), yt_keyboard ? 180U : 38U);
 yt_draw_loupe(332, 28, yt_keyboard ? crimson : muted);
 text_wrap_clip(348, 21, yt_query[0] ? yt_query : "Szukaj filmów, muzyki, URL...", 1,
                yt_query[0] ? white : muted, 34, 1, 346, 14, 648, 44);

 /* Primary Red Search Button */
 bento_fill_rr(666, 10, 112, 38, 19, crimson, 255U);
 text(690, 21, "SZUKAJ", 1, white);

 /* Cast & VCODEC Compact Status */
 bento_fill_rr(788, 10, 130, 38, 19, rgb(28, 32, 46), 245U);
 bento_stroke_rr(788, 10, 130, 38, 19, rgb(255, 255, 255), 42U);
 text(808, 21, "CAST NA TV", 1, white);

 bento_fill_rr(926, 10, 82, 38, 19, yt_vcodec_ready ? rgb(14, 48, 40) : rgb(30, 24, 36), 245U);
 bento_dot(940, 29, 4, yt_vcodec_ready ? mint : muted);
 text(950, 21, "HW", 1, yt_vcodec_ready ? mint : muted);

 if (yt_keyboard) {
  bento_fill_rr(18, 68, 988, 514, 20, rgb(14, 16, 24), 252U);
  bento_stroke_rr(18, 68, 988, 514, 20, crimson, 130U);
  text_wrap_clip(40, 88, yt_query[0] ? yt_query : "Wpisz nazwę filmu, kanału lub link YouTube...", 2,
                 yt_query[0] ? white : muted, 46, 1, 36, 82, 980, 128);
  bento_hline(36, 134, 952, crimson, 95U);
  int km = yt_kb_mode == 2 ? 2 : 0;
  for (int row = 0; row < 4; row++) {
   const char *keys = key_rows[km][row];
   int n = (int)strlen(keys), start = (W - 88 * n) / 2;
   for (int i = 0; i < n; i++) {
    char s[2] = {keys[i], 0};
    wifi_button(start + i * 88, 152 + row * 54, 82, 46, s, 0, 2);
   }
  }
  music_pill_btn(36, 382, 128, 48, yt_kb_mode == 2 ? "ABC" : "123 / #", yt_kb_mode == 2, 0);
  music_pill_btn(176, 382, 210, 48, "SPACJA", 0, 0);
  music_pill_btn(398, 382, 120, 48, "USUŃ", 0, 0);
  music_pill_btn(530, 382, 126, 48, "WYCZYŚĆ", 0, 0);
  bento_fill_rr(668, 382, 154, 48, 24, crimson, 255U);
  text(712, 398, "SZUKAJ", 1, white);
  bento_fill_rr(834, 382, 150, 48, 24, white, 255U);
  text(872, 398, "ODTWÓRZ", 1, dark);
  music_pill_btn(36, 512, 168, 44, "ZAMKNIJ", 0, 0);
  text_wrap_clip(224, 526, yt_status, 1, muted, 74, 1, 220, 516, 984, 558);
  return;
 }

 /* Netflix Full-Bleed Hero Billboard (x=18..1006, y=68..324, 988x256) */
 int hx = 18, hy = 68, hw = 988, hh = 256;
 bento_fill_rr_grad(hx, hy, hw, hh, 18, rgb(28, 14, 24), rgb(12, 14, 22), 255U);
 char hero_ppm[48];
 int drew_hero = 0;
 if (yt_selected >= 0 && yt_selected < 4) {
  snprintf(hero_ppm, sizeof hero_ppm, "/run/pd10/yt-thumb-%d.ppm", yt_selected);
  drew_hero = yt_draw_ppm_box(hero_ppm, hx + 4, hy + 4, hw - 8, hh - 8, 1);
 }
 if (!drew_hero) drew_hero = yt_draw_ppm_box("/run/pd10/yt-thumb.ppm", hx + 4, hy + 4, hw - 8, hh - 8, 1);
 if (!drew_hero) {
  /* Atmospheric cinema glow rings on right side when thumbnail not yet fetched */
  bento_dot(hx + hw - 220, hy + 124, 108, rgb(42, 16, 28));
  bento_dot(hx + hw - 220, hy + 124, 76, rgb(64, 18, 34));
  bento_dot(hx + hw - 220, hy + 124, 44, crimson);
  yt_draw_play_glyph(hx + hw - 220, hy + 124, 14, yt_playing, white);
 }
 bento_stroke_rr(hx, hy, hw, hh, 18, yt_playing ? crimson : rgb(255, 255, 255), yt_playing ? 175U : 44U);

 /* Hero Metadata Badges */
 bento_fill_rr(hx + 26, hy + 20, 96, 24, 12, crimson, 255U);
 text(hx + 38, hy + 26, yt_has_results ? "● WYNIK YT" : "● YOUTUBE", 1, white);
 char hbadge[24] = "HD";
 if (yt_selected >= 0 && yt_selected < yt_list_count) yt_extract_badge(yt_list[yt_selected].channel, hbadge, sizeof hbadge);
 bento_fill_rr(hx + 132, hy + 20, 74, 24, 12, rgb(28, 32, 44), 225U);
 bento_stroke_rr(hx + 132, hy + 20, 74, 24, 12, rgb(255, 255, 255), 54U);
 text(hx + 148, hy + 26, hbadge, 1, white);

 /* Hero Title & Subtitle */
 const char *hero_title = (yt_selected >= 0 && yt_selected < yt_list_count && yt_list[yt_selected].title[0])
                          ? yt_list[yt_selected].title : (yt_title[0] ? yt_title : "Wyszukaj film na YouTube");
 const char *hero_chan = (yt_selected >= 0 && yt_selected < yt_list_count) ? yt_list[yt_selected].channel : "";
 text_wrap_clip(hx + 26, hy + 58, hero_title, 2, white, 28, 2, hx + 24, hy + 52, hx + 580, hy + 138);
 text_wrap_clip(hx + 26, hy + 144, hero_chan[0] ? hero_chan : "YouTube — brak wybranych wyników", 1, rgb(209, 213, 219), 52, 1,
                hx + 24, hy + 140, hx + 580, hy + 164);
 text_wrap_clip(hx + 26, hy + 168, yt_status, 1, strstr(yt_status, "Błąd") ? crimson : yt_playing ? mint : rgb(229, 231, 235), 56, 1,
                hx + 24, hy + 164, hx + 600, hy + 188);

 /* Netflix Primary CTA Buttons Row (y = hy + 194 = 262, h = 44) */
 bento_fill_rr(hx + 26, hy + 194, 174, 44, 10, yt_playing ? crimson : white, 255U);
 yt_draw_play_glyph(hx + 52, hy + 216, 7, yt_playing, yt_playing ? white : dark);
 text(hx + 72, hy + 208, yt_playing ? "PAUZA" : "ODTWÓRZ", 1, yt_playing ? white : dark);

 bento_fill_rr(hx + 212, hy + 194, 162, 44, 10, rgb(36, 40, 54), 225U);
 bento_stroke_rr(hx + 212, hy + 194, 162, 44, 10, rgb(255, 255, 255), 70U);
 text(hx + 246, hy + 208, "CAST NA TV", 1, white);

 bento_fill_rr(hx + 386, hy + 194, 106, 44, 10, rgb(28, 31, 42), 215U);
 bento_stroke_rr(hx + 386, hy + 194, 106, 44, 10, rgb(255, 255, 255), 50U);
 text(hx + 414, hy + 208, yt_playing ? "■ STOP" : "SZUKAJ", 1, white);

 /* Sleek Crimson Progress Line at bottom of Hero when playing */
 if (yt_playing) {
  bento_fill_rr(hx + 16, hy + hh - 8, hw - 32, 4, 2, rgb(42, 46, 58), 255U);
  int pw = ((hw - 32) * yt_progress) / 100;
  if (pw > 8) bento_fill_rr(hx + 16, hy + hh - 8, pw, 4, 2, crimson, 255U);
 }

 /* Section Header + Quick Netflix Genre Chips (y=334..368) */
 text(22, 344, yt_has_results ? "WYNIKI WYSZUKIWANIA" : "POLECANE DLA CIEBIE", 1, white);
 static const char *const chips[4] = {"LO-FI", "MUZYKA", "4K NATURA", "WIADOMOŚCI"};
 for (int i = 0; i < 4; i++) {
  int cx = 460 + i * 138;
  bento_fill_rr(cx, 336, 130, 30, 15, rgb(22, 25, 36), 245U);
  bento_stroke_rr(cx, 336, 130, 30, 15, rgb(255, 255, 255), 42U);
  text_wrap_clip(cx + 12, 344, chips[i], 1, rgb(229, 231, 235), 14, 1, cx + 6, 338, cx + 124, 364);
 }

 /* Netflix Horizontal 4-Card 16:9 Poster Rail (y=376..574) */
 if (yt_list_count == 0) {
  bento_fill_rr(18, 376, 988, 198, 16, rgb(16, 18, 26), 255U);
  bento_stroke_rr(18, 376, 988, 198, 16, rgb(255, 255, 255), 34U);
  text_wrap_clip(48, 434, "Brak wyników wyszukiwania", 2, white, 40, 1, 44, 424, 964, 472);
  text_wrap_clip(48, 480, yt_status, 1, strstr(yt_status, "Błąd") ? crimson : muted, 84, 2, 44, 474, 964, 540);
 } else {
  for (int i = 0; i < yt_list_count && i < 4; i++) {
   int rx = 18 + i * 250, ry = 376, rw = 236, rh = 198;
   int sel = (yt_selected == i);
   bento_fill_rr(rx, ry, rw, rh, 14, rgb(18, 20, 30), 255U);

   /* Top 16:9 Poster Thumbnail (232x126) */
   char ppath[48];
   snprintf(ppath, sizeof ppath, "/run/pd10/yt-thumb-%d.ppm", i);
   static const uint16_t fb_top[4] = {0x9884, 0x19e8, 0x414a, 0x2229};
   if (!yt_draw_ppm_box(ppath, rx + 2, ry + 2, rw - 4, 126, 0)) {
    bento_fill_rr_grad(rx + 2, ry + 2, rw - 4, 126, 12, fb_top[i & 3], rgb(14, 16, 24), 255U);
    bento_dot(rx + rw / 2, ry + 64, 24, sel ? crimson : rgb(34, 38, 54));
    yt_draw_play_glyph(rx + rw / 2, ry + 64, 8, 0, white);
   }
   /* Duration/LIVE pill bottom-right of thumbnail */
   char cbadge[24];
   yt_extract_badge(yt_list[i].channel, cbadge, sizeof cbadge);
   int is_live = !strcmp(cbadge, "LIVE");
   bento_fill_rr(rx + rw - 68, ry + 102, 60, 20, 6, is_live ? crimson : rgb(10, 12, 18), 230U);
   text_wrap_clip(rx + rw - 62, ry + 105, cbadge, 1, white, 7, 1, rx + rw - 66, ry + 102, rx + rw - 8, ry + 122);

   /* Card Title & Channel */
   text_wrap_clip(rx + 10, ry + 134, yt_list[i].title, 1, white, 26, 2, rx + 8, ry + 132, rx + rw - 8, ry + 172);
   text_wrap_clip(rx + 10, ry + 174, yt_list[i].channel, 1, sel ? crimson : muted, 26, 1, rx + 8, ry + 172, rx + rw - 8, ry + 194);

   /* Netflix Crimson Selection Focus Frame */
   bento_stroke_rr(rx, ry, rw, rh, 14, sel ? crimson : rgb(255, 255, 255), sel ? 235U : 34U);
   if (sel) bento_fill_rr(rx + 18, ry + rh - 4, rw - 36, 4, 2, crimson, 255U);
  }
 }
}

static void yt_ui_touch(int x, int y) {
 /* Top bar */
 if (hit(x, y, 16, 10, 102, 38)) { desktop_page = 0; yt_keyboard = 0; return; }
 if (hit(x, y, 312, 10, 344, 38)) { yt_keyboard = 1; return; }
 if (hit(x, y, 666, 10, 112, 38)) { yt_trigger_search(yt_query); return; }
 if (hit(x, y, 788, 10, 130, 38)) {
  const char *target = (yt_selected >= 0 && yt_selected < yt_list_count) ? yt_list[yt_selected].url : yt_query;
  if (target[0]) {
   snprintf(yt_status, sizeof yt_status, "Wysyłanie na Chromecast...");
   yt_write_request("cast", target);
  } else {
   snprintf(yt_status, sizeof yt_status, "Najpierw wybierz film lub użyj SZUKAJ.");
  }
  return;
 }

 if (yt_keyboard) {
  if (hit(x, y, 36, 512, 168, 44)) { yt_keyboard = 0; return; }
  if (y >= 152 && y < 368) {
   int km = yt_kb_mode == 2 ? 2 : 0;
   int row = (y - 152) / 54;
   if (row >= 0 && row < 4) {
    const char *keys = key_rows[km][row];
    int n = (int)strlen(keys), start = (W - 88 * n) / 2;
    if (x >= start && x < start + n * 88 && (x - start) % 88 < 82 && (y - 152) % 54 < 46) {
     size_t len = strlen(yt_query);
     if (len + 1 < sizeof yt_query) { yt_query[len] = keys[(x - start) / 88]; yt_query[len + 1] = 0; }
    }
   }
   return;
  }
  if (hit(x, y, 36, 382, 128, 48)) { yt_kb_mode = yt_kb_mode == 2 ? 0 : 2; }
  else if (hit(x, y, 176, 382, 210, 48)) {
   size_t len = strlen(yt_query);
   if (len + 1 < sizeof yt_query) { yt_query[len] = ' '; yt_query[len + 1] = 0; }
  } else if (hit(x, y, 398, 382, 120, 48)) {
   size_t len = strlen(yt_query);
   if (len) yt_query[len - 1] = 0;
  } else if (hit(x, y, 530, 382, 126, 48)) {
   yt_query[0] = 0;
  } else if (hit(x, y, 668, 382, 154, 48)) {
   yt_trigger_search(yt_query);
  } else if (hit(x, y, 834, 382, 150, 48)) {
   if (yt_query[0]) {
    yt_playing = 1;
    snprintf(yt_title, sizeof yt_title, "%.191s", yt_query);
    snprintf(yt_status, sizeof yt_status, "Pobieranie strumienia MP4...");
    yt_write_request("play", yt_query);
    yt_keyboard = 0;
   }
  }
  return;
 }

 /* Hero Billboard CTAs (hx=18, hy=68 -> buttons at y=262, h=44) */
 if (hit(x, y, 44, 262, 174, 44)) {
  const char *target = (yt_selected >= 0 && yt_selected < yt_list_count) ? yt_list[yt_selected].url : yt_query;
  if (!yt_playing && target[0]) {
   yt_playing = 1;
   snprintf(yt_status, sizeof yt_status, "Pobieranie strumienia MP4...");
   yt_write_request("play", target);
  } else {
   yt_playing = !yt_playing;
   yt_write_request(yt_playing ? "resume" : "pause", target);
  }
  return;
 }
 if (hit(x, y, 230, 262, 162, 44)) {
  const char *target = (yt_selected >= 0 && yt_selected < yt_list_count) ? yt_list[yt_selected].url : yt_query;
  if (target[0]) {
   snprintf(yt_status, sizeof yt_status, "Wysyłanie na Chromecast...");
   yt_write_request("cast", target);
  }
  return;
 }
 if (hit(x, y, 404, 262, 106, 44)) {
  if (yt_playing) {
   yt_playing = 0;
   yt_write_request("stop", "");
  } else {
   yt_keyboard = 1;
  }
  return;
 }

 /* Quick Genre Search Chips (y=336..366) */
 static const char *const chip_queries[4] = {
  "lofi hip hop radio", "najnowsze hity muzyka", "4k nature relax hdr", "wiadomosci polska na zywo"
 };
 for (int i = 0; i < 4; i++) {
  if (hit(x, y, 460 + i * 138, 336, 130, 30)) {
   yt_trigger_search(chip_queries[i]);
   return;
  }
 }

 /* Horizontal 4-Card 16:9 Poster Rail (y=376..574) */
 for (int i = 0; i < yt_list_count && i < 4; i++) {
  if (hit(x, y, 18 + i * 250, 376, 236, 198)) {
   yt_selected = i;
   yt_playing = 1;
   snprintf(yt_title, sizeof yt_title, "%.71s", yt_list[i].title);
   snprintf(yt_status, sizeof yt_status, "Ładowanie: %.71s...", yt_list[i].title);
   yt_write_request("play", yt_list[i].url);
   return;
  }
 }
}

#endif
