#ifndef PD10_YT_UI_H
#define PD10_YT_UI_H

/* Fullscreen YouTube DL + vcodec + Cast desktop (desktop_page == 1), modern Bento Glass UI. */

static int desktop_page; /* -1 = Home Assistant, 0 = Home, 1 = YouTube DL */

struct yt_item {
 char title[72];
 char channel[48];
 char url[128];
};

static char yt_query[192] = "";
static char yt_status[192] = "Wpisz frazę i kliknij SZUKAJ lub wybierz pozycję z listy.";
static char yt_title[192] = "Wybierz film lub wyszukaj na YouTube";
static int yt_playing;
static int yt_keyboard;
static int yt_kb_mode; /* 0 = abc, 2 = 123/# */
static int yt_vcodec_ready = -1;
static int yt_progress = 28;
static int yt_selected = -1;
static struct yt_item yt_list[4];
static int yt_list_count;

static void yt_seed_items(void) {
 if (yt_list_count > 0) return;
 struct yt_item def[4] = {
  {"Lofi Hip Hop Radio 24/7", "Lofi Girl • LIVE", "ytsearch1:lofi hip hop radio"},
  {"4K Nature Relax HDR", "Demo H.264 • 10:00", "ytsearch1:4k nature relax"},
  {"Jazz Cafe Ambience", "Smooth Jazz • LIVE", "ytsearch1:jazz cafe ambience"},
  {"Wiadomości na żywo", "News PL • LIVE", "ytsearch1:wiadomosci na zywo"}
 };
 memcpy(yt_list, def, sizeof def);
 yt_list_count = 4;
}

static void yt_check_vcodec(void) {
 if (yt_vcodec_ready >= 0) return;
 struct stat st;
 yt_vcodec_ready = (stat("/dev/pd10-vcodec", &st) == 0) ? 1 : 0;
}

static void yt_write_request(const char *cmd, const char *arg) {
 FILE *f = fopen("/run/pd10/yt-request.txt", "wb");
 if (!f) {
  snprintf(yt_status, sizeof yt_status, "Błąd zapisu /run/pd10/yt-request.txt");
  return;
 }
 fprintf(f, "%s\n%s\n", cmd, arg ? arg : "");
 fclose(f);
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
  if (idx > 0) yt_list_count = idx;
  fclose(rf);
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
 bento_fill_rr(x, y, 44, 30, 8, rgb(225, 29, 72), 255U);
 yt_draw_play_glyph(x + 22, y + 15, 7, 0, rgb(255, 255, 255));
}

static void yt_draw_loupe(int cx, int cy, uint16_t col) {
 bento_dot(cx, cy, 7, col);
 bento_dot(cx, cy, 4, rgb(18, 30, 50));
 bento_fill_rr(cx + 4, cy + 4, 6, 3, 1, col, 255U);
}

/* Render decoded 1024x600 P6 PPM video thumbnail scaled cleanly into the 16:9 stage. */
static int yt_draw_thumb_stage(int sx, int sy, int sw, int sh) {
 FILE *f = fopen("/run/pd10/yt-thumb.ppm", "rb");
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
  int src_y = (dy * H) / sh;
  if (fseek(f, data_start + (long)src_y * (long)(W * 3), SEEK_SET) != 0) break;
  if (fread(row, 1, sizeof row, f) != sizeof row) break;
  uint16_t *dst = pixels + (sy + dy) * W + sx;
  for (int dx = 0; dx < sw; dx++) {
   int src_x = (dx * W) / sw;
   unsigned r = row[src_x * 3], g = row[src_x * 3 + 1], b = row[src_x * 3 + 2];
   /* Soft bottom vignette so title & progress bar stay sharp over any thumbnail */
   if (dy > sh * 58 / 100) { r = r * 2 / 5; g = g * 2 / 5; b = b * 2 / 5; }
   dst[dx] = rgb(r, g, b);
  }
 }
 fclose(f);
 return 1;
}

static void yt_ui_render(void) {
 uint16_t white = rgb(241, 245, 249), muted = rgb(148, 163, 184);
 uint16_t red = rgb(244, 63, 94), mint = rgb(52, 211, 153), sky = rgb(56, 189, 248);
 uint16_t violet = rgb(167, 139, 250);
 yt_seed_items();
 yt_check_vcodec();
 yt_poll_status();
 bento_sub_bg();

 /* Modern YouTube TV Top Bar with Search Box + SZUKAJ + CAST */
 music_pill_btn(20, 14, 114, 44, "← PULPIT", 0, 0);
 yt_draw_logo(146, 21);

 /* Interactive Search Bar */
 bento_glass_elevated(202, 14, 456, 44, 22, rgb(18, 30, 50), rgb(12, 20, 36), 235U,
                      yt_keyboard ? sky : rgb(148, 163, 184), yt_keyboard ? 170U : 72U,
                      rgb(255, 255, 255), 36U);
 yt_draw_loupe(224, 35, yt_keyboard ? sky : muted);
 text_wrap_clip(242, 28, yt_query[0] ? yt_query : "Szukaj na YouTube lub wklej URL...", 1,
                yt_query[0] ? white : muted, 40, 1, 240, 20, 648, 52);

 music_pill_btn(668, 14, 150, 44, "SZUKAJ", 1, 2);
 music_pill_btn(828, 14, 176, 44, "CAST NA TV", 0, 3);

 if (yt_keyboard) {
  bento_glass_elevated(20, 74, 984, 492, 22, rgb(16, 26, 44), rgb(10, 16, 30), 240U,
                       sky, 110U, rgb(255, 255, 255), 38U);
  text_wrap_clip(40, 92, yt_query[0] ? yt_query : "Wpisz nazwę filmu, kanału lub link YouTube...", 2,
                 yt_query[0] ? white : muted, 46, 1, 36, 86, 980, 132);
  bento_hline(36, 138, 952, sky, 70U);
  int km = yt_kb_mode == 2 ? 2 : 0;
  for (int row = 0; row < 4; row++) {
   const char *keys = key_rows[km][row];
   int n = (int)strlen(keys), start = (W - 88 * n) / 2;
   for (int i = 0; i < n; i++) {
    char s[2] = {keys[i], 0};
    wifi_button(start + i * 88, 156 + row * 54, 82, 46, s, 0, 2);
   }
  }
  music_pill_btn(36, 386, 128, 48, yt_kb_mode == 2 ? "ABC" : "123 / #", yt_kb_mode == 2, 0);
  music_pill_btn(176, 386, 210, 48, "SPACJA", 0, 0);
  music_pill_btn(398, 386, 120, 48, "USUŃ", 0, 0);
  music_pill_btn(530, 386, 126, 48, "WYCZYŚĆ", 0, 0);
  music_pill_btn(668, 386, 154, 48, "SZUKAJ", 1, 2);
  music_pill_btn(834, 386, 150, 48, "ODTWÓRZ", 1, 3);
  music_pill_btn(36, 496, 170, 44, "ZAMKNIJ", 0, 0);
  text_wrap_clip(224, 510, yt_status, 1, muted, 74, 1, 220, 502, 984, 540);
  return;
 }

 /* Left Column: 16:9 Hero Video Stage (x=20..668, y=74..432) */
 bento_glass_elevated(20, 74, 648, 358, 22, rgb(16, 24, 42), rgb(8, 12, 24), 242U,
                      yt_playing ? red : rgb(148, 163, 184), yt_playing ? 150U : 64U,
                      rgb(255, 255, 255), 40U);
 (void)yt_draw_thumb_stage(28, 82, 632, 342);
 /* Top red cinema accent strip */
 bento_fill_rr(44, 76, 110, 4, 2, red, 255U);

 /* VCODEC status badge inside stage top-right */
 bento_glass(466, 90, 184, 32, 16, yt_vcodec_ready ? rgb(14, 64, 52) : rgb(42, 30, 48), 220U,
             yt_vcodec_ready ? mint : violet, 130U);
 bento_dot(484, 106, 5, yt_vcodec_ready ? mint : violet);
 text(496, 98, yt_vcodec_ready ? "VCODEC HW: OK" : "VCODEC: BRAK", 1, yt_vcodec_ready ? mint : muted);

 /* Ambient stage glow + Play/Pause center disc */
 bento_dot(344, 210, 54, yt_playing ? rgb(90, 20, 40) : rgb(24, 36, 56));
 bento_dot(344, 210, 42, yt_playing ? red : rgb(44, 60, 88));
 yt_draw_play_glyph(344, 210, 14, yt_playing, white);

 /* Video Title & Status */
 text_wrap_clip(42, 290, yt_title, 2, white, 30, 1, 36, 284, 650, 324);
 text_wrap_clip(42, 330, yt_status, 1, yt_playing ? mint : muted, 60, 1, 36, 326, 650, 356);

 /* Modern red scrubber progress bar */
 bento_fill_rr(42, 376, 604, 8, 4, rgb(30, 41, 59), 255U);
 int pw = (604 * (yt_playing ? yt_progress : 0)) / 100;
 if (pw > 8) {
  bento_fill_rr(42, 376, pw, 8, 4, red, 255U);
  bento_dot(42 + pw, 380, 7, white);
 }
 text(42, 398, yt_playing ? "● LIVE / H.264 VCODEC" : "Gotowe • wybierz film lub użyj SZUKAJ", 1, muted);

 /* Left Transport Controls Row (y=448..504) */
 music_pill_btn(20, 448, 168, 52, yt_playing ? "PAUZA" : "ODTWÓRZ", 1, yt_playing ? 0 : 2);
 music_pill_btn(200, 448, 128, 52, "STOP", 0, 0);
 music_pill_btn(340, 448, 156, 52, "WYSZUKAJ", 0, 0);
 music_pill_btn(508, 448, 160, 52, "CAST TV", 0, 3);

 /* Right Column: Search Results / Quick Playlist (x=684..1004, y=74..500) */
 bento_glass_elevated(684, 74, 320, 426, 22, rgb(18, 28, 48), rgb(11, 18, 34), 235U,
                      rgb(148, 163, 184), 68U, rgb(255, 255, 255), 36U);
 text(704, 92, "WYNIKI / KOLEJKA", 1, sky);
 bento_hline(704, 118, 280, rgb(148, 163, 184), 48U);

 for (int i = 0; i < yt_list_count && i < 4; i++) {
  int ry = 132 + i * 88;
  int sel = (yt_selected == i);
  bento_glass(698, ry, 292, 76, 14, sel ? rgb(56, 22, 42) : rgb(22, 34, 56), 230U,
              sel ? red : rgb(148, 163, 184), sel ? 160U : 54U);
  /* Mini 16:9 thumbnail box */
  bento_fill_rr_grad(708, ry + 12, 68, 52, 8, sel ? rgb(190, 24, 93) : rgb(30, 58, 95), rgb(12, 22, 40), 255U);
  yt_draw_play_glyph(742, ry + 38, 8, 0, white);
  text_wrap_clip(786, ry + 12, yt_list[i].title, 1, white, 19, 2, 784, ry + 8, 982, ry + 50);
  text_wrap_clip(786, ry + 52, yt_list[i].channel, 1, sel ? red : muted, 19, 1, 784, ry + 48, 982, ry + 72);
 }

 /* Footer hint */
 text(24, 564, "Pulpit +1: YouTube DL • Wpisz frazę i kliknij SZUKAJ • Przesuń w prawo -> Pulpit główny", 1, muted);
}

static void yt_ui_touch(int x, int y) {
 if (hit(x, y, 20, 14, 114, 44)) { desktop_page = 0; yt_keyboard = 0; return; }
 if (hit(x, y, 202, 14, 456, 44)) { yt_keyboard = 1; return; }
 if (hit(x, y, 668, 14, 150, 44)) {
  if (yt_query[0]) {
   snprintf(yt_status, sizeof yt_status, "Szukanie: %.140s...", yt_query);
   yt_write_request("search", yt_query);
   yt_keyboard = 0;
  } else {
   yt_keyboard = 1;
  }
  return;
 }
 if (hit(x, y, 828, 14, 176, 44)) {
  const char *target = yt_query[0] ? yt_query : (yt_selected >= 0 && yt_selected < yt_list_count ? yt_list[yt_selected].url : "");
  if (target[0]) {
   snprintf(yt_status, sizeof yt_status, "Wysyłanie na Chromecast: %.120s...", target);
   yt_write_request("cast", target);
  } else {
   snprintf(yt_status, sizeof yt_status, "Najpierw wybierz film lub wpisz frazę w SZUKAJ.");
  }
  return;
 }

 if (yt_keyboard) {
  if (hit(x, y, 36, 496, 170, 44)) { yt_keyboard = 0; return; }
  if (y >= 156 && y < 372) {
   int km = yt_kb_mode == 2 ? 2 : 0;
   int row = (y - 156) / 54;
   if (row >= 0 && row < 4) {
    const char *keys = key_rows[km][row];
    int n = (int)strlen(keys), start = (W - 88 * n) / 2;
    if (x >= start && x < start + n * 88 && (x - start) % 88 < 82 && (y - 156) % 54 < 46) {
     size_t len = strlen(yt_query);
     if (len + 1 < sizeof yt_query) { yt_query[len] = keys[(x - start) / 88]; yt_query[len + 1] = 0; }
    }
   }
   return;
  }
  if (hit(x, y, 36, 386, 128, 48)) { yt_kb_mode = yt_kb_mode == 2 ? 0 : 2; }
  else if (hit(x, y, 176, 386, 210, 48)) {
   size_t len = strlen(yt_query);
   if (len + 1 < sizeof yt_query) { yt_query[len] = ' '; yt_query[len + 1] = 0; }
  } else if (hit(x, y, 398, 386, 120, 48)) {
   size_t len = strlen(yt_query);
   if (len) yt_query[len - 1] = 0;
  } else if (hit(x, y, 530, 386, 126, 48)) {
   yt_query[0] = 0;
  } else if (hit(x, y, 668, 386, 154, 48)) {
   if (yt_query[0]) {
    snprintf(yt_status, sizeof yt_status, "Szukanie na YouTube: %.130s...", yt_query);
    yt_write_request("search", yt_query);
    yt_keyboard = 0;
   }
  } else if (hit(x, y, 834, 386, 150, 48)) {
   if (yt_query[0]) {
    yt_playing = 1;
    snprintf(yt_title, sizeof yt_title, "%.191s", yt_query);
    snprintf(yt_status, sizeof yt_status, "Wysłano do yt-dlp + vcodec...");
    yt_write_request("play", yt_query);
    yt_keyboard = 0;
   }
  }
  return;
 }

 /* Video stage tap or Play/Pause */
 if (hit(x, y, 20, 448, 168, 52) || hit(x, y, 290, 156, 108, 108)) {
  yt_playing = !yt_playing;
  yt_write_request(yt_playing ? "resume" : "pause", yt_query);
 } else if (hit(x, y, 200, 448, 128, 52)) {
  yt_playing = 0;
  yt_write_request("stop", "");
 } else if (hit(x, y, 340, 448, 156, 52)) {
  yt_keyboard = 1;
 } else if (hit(x, y, 508, 448, 160, 52)) {
  const char *target = yt_query[0] ? yt_query : (yt_selected >= 0 && yt_selected < yt_list_count ? yt_list[yt_selected].url : "");
  if (target[0]) {
   snprintf(yt_status, sizeof yt_status, "Wysyłanie na Chromecast: %.120s...", target);
   yt_write_request("cast", target);
  } else {
   snprintf(yt_status, sizeof yt_status, "Najpierw wybierz film lub użyj SZUKAJ.");
  }
 } else {
  /* Right playlist / search results cards */
  for (int i = 0; i < yt_list_count && i < 4; i++) {
   if (hit(x, y, 698, 132 + i * 88, 292, 76)) {
    yt_selected = i;
    yt_playing = 1;
    snprintf(yt_title, sizeof yt_title, "%.71s", yt_list[i].title);
    snprintf(yt_query, sizeof yt_query, "%.127s", yt_list[i].url);
    snprintf(yt_status, sizeof yt_status, "Uruchamianie: %.71s...", yt_list[i].title);
    yt_write_request("play", yt_list[i].url);
    return;
   }
  }
 }
}

#endif
