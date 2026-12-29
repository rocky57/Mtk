#ifndef PD10_YT_UI_H
#define PD10_YT_UI_H

/* Fullscreen YouTube DL + vcodec player desktop (desktop_page == 1), Bento Glass UI. */

static int desktop_page; /* -1 = Home Assistant, 0 = Home, 1 = YouTube DL */

static char yt_query[192] = "";
static char yt_status[192] = "Wklej link YouTube lub wpisz frazę, aby odtworzyć przez vcodec.";
static char yt_title[192] = "Gotowy do odtwarzania";
static int yt_playing;
static int yt_keyboard;
static int yt_vcodec_ready = -1;
static int yt_progress = 32;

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
 if (!f) return;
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

static void yt_draw_play_glyph(int cx, int cy, int playing, uint16_t col) {
 if (playing) {
  bento_fill_rr(cx - 12, cy - 14, 9, 28, 3, col, 255U);
  bento_fill_rr(cx + 3, cy - 14, 9, 28, 3, col, 255U);
 } else {
  for (int dy = -14; dy <= 14; dy++) {
   int w = 22 - (abs(dy) * 22) / 15;
   if (w > 0) bento_fill_rr(cx - 8, cy + dy, w, 1, 0, col, 255U);
  }
 }
}

static void yt_ui_render(void) {
 uint16_t white = rgb(241, 245, 249), muted = rgb(148, 163, 184), red = rgb(244, 63, 94), mint = rgb(52, 211, 153), sky = rgb(56, 189, 248);
 yt_check_vcodec();
 yt_poll_status();
 bento_sub_bg();

 /* Modern top bar */
 music_pill_btn(24, 16, 130, 44, "PULPIT", 0, 0);
 bento_dot(184, 38, 12, red);
 text(206, 22, "YouTube DL", 2, white);
 music_pill_btn(400, 18, 172, 40, yt_vcodec_ready ? "VCODEC AKTYWNY" : "VCODEC OFFLINE", yt_vcodec_ready == 1, yt_vcodec_ready ? 2 : 0);
 music_pill_btn(586, 18, 214, 40, "CAST NA TV", 0, 3);
 music_pill_btn(816, 16, 184, 44, yt_keyboard ? "ZAMKNIJ" : "SZUKAJ / LINK", yt_keyboard, 3);

 if (yt_keyboard) {
  bento_glass_elevated(24, 76, 976, 66, 18, rgb(22, 36, 58), rgb(14, 24, 40), 230U, sky, 120U, rgb(255, 255, 255), 40U);
  text_wrap_clip(44, 94, yt_query[0] ? yt_query : "Wpisz frazę lub wklej link YouTube...", 2, yt_query[0] ? white : muted, 46, 1, 36, 82, 984, 136);
  for (int row = 0; row < 4; row++) {
   const char *keys = key_rows[0][row];
   int n = (int)strlen(keys), start = (W - 88 * n) / 2;
   for (int i = 0; i < n; i++) {
    char s[2] = {keys[i], 0};
    wifi_button(start + i * 88, 166 + row * 52, 82, 46, s, 0, 2);
   }
  }
  music_pill_btn(24, 396, 240, 48, "SPACJA", 0, 0);
  music_pill_btn(280, 396, 160, 48, "USUŃ", 0, 0);
  music_pill_btn(456, 396, 160, 48, "WYCZYŚĆ", 0, 0);
  music_pill_btn(632, 396, 368, 48, "ODTWÓRZ (YT-DL + VCODEC)", 1, 2);
  text(24, 564, "Przesuń w prawo, aby wrócić na Pulpit.", 1, muted);
  return;
 }

 /* Hero Bento Glass Video Card */
 bento_glass_elevated(24, 76, 976, 386, 24, rgb(18, 28, 48), rgb(10, 16, 30), 238U,
                      yt_playing ? red : rgb(148, 163, 184), yt_playing ? 140U : 64U,
                      rgb(255, 255, 255), 42U);

 /* Center play/pause glass disc */
 bento_dot(512, 214, 46, yt_playing ? red : rgb(30, 41, 59));
 bento_dot(512, 214, 38, yt_playing ? rgb(225, 29, 72) : rgb(51, 65, 85));
 yt_draw_play_glyph(512, 214, yt_playing, white);

 /* Track title & status */
 text_wrap_clip(52, 292, yt_title, 2, white, 44, 1, 44, 286, 980, 330);
 text_wrap_clip(52, 336, yt_status, 1, yt_playing ? mint : muted, 88, 1, 44, 330, 980, 364);

 /* Sleek progress bar */
 bento_fill_rr(52, 386, 920, 10, 5, rgb(30, 41, 59), 220U);
 int pw = (920 * (yt_playing ? yt_progress : 0)) / 100;
 if (pw > 10) bento_fill_rr(52, 386, pw, 10, 5, red, 255U);
 text(52, 410, yt_playing ? "STREAMING HD • H.264 VCODEC" : "OCZEKIWANIE NA STRUMIEŃ", 1, muted);

 /* Transport controls */
 music_pill_btn(24, 480, 230, 52, yt_playing ? "PAUZA" : "ODTWÓRZ", 1, yt_playing ? 0 : 2);
 music_pill_btn(270, 480, 180, 52, "STOP", 0, 0);
 music_pill_btn(466, 480, 276, 52, "WPISZ LINK / SZUKAJ", 0, 3);
 music_pill_btn(758, 480, 242, 52, "ODŚWIEŻ", 0, 0);
 text(24, 564, "Pulpit +1: YouTube DL (/dev/pd10-vcodec) • Przesuń w prawo -> Pulpit", 1, muted);
}

static void yt_ui_touch(int x, int y) {
 if (hit(x, y, 24, 16, 130, 44)) { desktop_page = 0; yt_keyboard = 0; return; }
 if (hit(x, y, 586, 18, 214, 40)) {
  if (yt_query[0]) {
   snprintf(yt_status, sizeof yt_status, "Wysyłanie strumienia YouTube na Chromecast...");
   yt_write_request("cast", yt_query);
  } else {
   snprintf(yt_status, sizeof yt_status, "Najpierw wpisz link lub frazę YouTube.");
  }
  return;
 }
 if (hit(x, y, 816, 16, 184, 44)) { yt_keyboard = !yt_keyboard; return; }

 if (yt_keyboard) {
  if (y >= 166 && y < 374) {
   int row = (y - 166) / 52;
   const char *keys = key_rows[0][row];
   int n = (int)strlen(keys), start = (W - 88 * n) / 2;
   if (x >= start && x < start + n * 88 && (x - start) % 88 < 82 && (y - 166) % 52 < 46) {
    size_t len = strlen(yt_query);
    if (len + 1 < sizeof yt_query) { yt_query[len] = keys[(x - start) / 88]; yt_query[len + 1] = 0; }
   }
   return;
  }
  if (hit(x, y, 24, 396, 240, 48)) {
   size_t len = strlen(yt_query);
   if (len + 1 < sizeof yt_query) { yt_query[len] = ' '; yt_query[len + 1] = 0; }
  } else if (hit(x, y, 280, 396, 160, 48)) {
   size_t len = strlen(yt_query);
   if (len) yt_query[len - 1] = 0;
  } else if (hit(x, y, 456, 396, 160, 48)) {
   yt_query[0] = 0;
  } else if (hit(x, y, 632, 396, 368, 48)) {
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

 if (hit(x, y, 24, 480, 230, 52) || hit(x, y, 460, 164, 104, 104)) {
  yt_playing = !yt_playing;
  yt_write_request(yt_playing ? "resume" : "pause", yt_query);
 } else if (hit(x, y, 270, 480, 180, 52)) {
  yt_playing = 0;
  yt_write_request("stop", "");
 } else if (hit(x, y, 466, 480, 276, 52)) {
  yt_keyboard = 1;
 } else if (hit(x, y, 758, 480, 242, 52)) {
  yt_poll_status();
 }
}

#endif
