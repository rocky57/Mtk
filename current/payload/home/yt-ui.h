#ifndef PD10_YT_UI_H
#define PD10_YT_UI_H

/* Fullscreen YouTube Cinema UI (desktop_page == 1), Netflix / Smart-TV dark aesthetic. */

/* desktop_page (-1 = Home Assistant, 0 = Home, 1 = YouTube) declared in nano-home.c */

struct yt_item {
 char title[72];
 char channel[48];
 char url[128];
};

static char yt_query[192] = "";
static char yt_status[192] = "Wpisz frazę w pasek wyszukiwania lub wybierz kategorię.";
static char yt_title[192] = "";
static int yt_playing, yt_play_pending;
static int yt_keyboard;
static int yt_kb_drawn;
static int yt_kb_text_only;
static int yt_kb_mode; /* 0 = abc, 2 = 123/# */
static int yt_vcodec_ready = -1;
static int yt_progress = 0;
static int yt_selected = -1;
static int yt_has_results;
static struct yt_item yt_list[4];
static int yt_list_count;

struct yt_cast_dev {
 char ip[32];
 char name[64];
};
static int yt_cast_modal;
static int yt_cast_page;
static int yt_cast_loading;
static int yt_login_modal;
static int yt_quality_idx = 0; /* 0=360p(640), 1=480p(854), 2=240p(426) */
static const int yt_quality_w[3] = { 640, 854, 426 };
static const char *const yt_quality_lbl[3] = { "360p", "480p", "240p" };
static time_t yt_login_ok_at;
static char yt_login_state[16] = "IDLE";
static char yt_login_code[32] = "";
static char yt_login_url[128] = "https://www.google.com/device";
static char yt_login_msg[128] = "";

static void yt_poll_login_file(void) {
 FILE *f = fopen("/run/pd10/yt-login.txt", "r");
 if (!f) return;
 char line[192];
 while (fgets(line, sizeof line, f)) {
  size_t l = strcspn(line, "\r\n");
  line[l] = 0;
  if (strncmp(line, "STATE=", 6) == 0) snprintf(yt_login_state, sizeof yt_login_state, "%.15s", line + 6);
  else if (strncmp(line, "CODE=", 5) == 0) snprintf(yt_login_code, sizeof yt_login_code, "%.31s", line + 5);
  else if (strncmp(line, "URL=", 4) == 0 && line[4]) snprintf(yt_login_url, sizeof yt_login_url, "%.127s", line + 4);
  else if (strncmp(line, "MSG=", 4) == 0) snprintf(yt_login_msg, sizeof yt_login_msg, "%.127s", line + 4);
 }
 fclose(f);
 if (yt_login_modal && strcmp(yt_login_state, "OK") == 0) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  if (!yt_login_ok_at) yt_login_ok_at = ts.tv_sec;
  else if (ts.tv_sec - yt_login_ok_at >= 2) { yt_login_modal = 0; yt_login_ok_at = 0; }
 } else if (strcmp(yt_login_state, "OK") != 0) {
  yt_login_ok_at = 0;
 }
}

/* Compact QR Version 3 (29x29, ECC-L: 55 data + 15 EC codewords) for URL + user_code */
static void yt_qr_draw(int ox, int oy, int scale, const char *url) {
 enum { N = 29, DC = 55, EC = 15 };
 uint8_t m[N][N], res[N][N];
 memset(m, 0, sizeof m);
 memset(res, 0, sizeof res);
 /* Finder patterns (7x7) + separators */
 static const int fp[3][2] = {{0, 0}, {N - 7, 0}, {0, N - 7}};
 for (int k = 0; k < 3; k++) {
  int fx = fp[k][0], fy = fp[k][1];
  for (int dy = -1; dy <= 7; dy++) {
   for (int dx = -1; dx <= 7; dx++) {
    int x = fx + dx, y = fy + dy;
    if (x < 0 || x >= N || y < 0 || y >= N) continue;
    res[y][x] = 1;
    if (dx >= 0 && dx < 7 && dy >= 0 && dy < 7) {
     int b = (dx == 0 || dx == 6 || dy == 0 || dy == 6 || (dx >= 2 && dx <= 4 && dy >= 2 && dy <= 4));
     m[y][x] = (uint8_t)b;
    }
   }
  }
 }
 /* Alignment pattern at (22,22) */
 for (int dy = -2; dy <= 2; dy++) {
  for (int dx = -2; dx <= 2; dx++) {
   int x = 22 + dx, y = 22 + dy;
   res[y][x] = 1;
   m[y][x] = (dx == -2 || dx == 2 || dy == -2 || dy == 2 || (dx == 0 && dy == 0)) ? 1 : 0;
  }
 }
 /* Timing patterns + dark module */
 for (int i = 8; i < N - 8; i++) {
  res[6][i] = res[i][6] = 1;
  m[6][i] = m[i][6] = (uint8_t)((i & 1) == 0);
 }
 res[N - 8][8] = 1;
 m[N - 8][8] = 1;
 /* Reserve format info */
 for (int i = 0; i < 9; i++) { res[8][i] = res[i][8] = 1; }
 for (int i = 0; i < 8; i++) { res[8][N - 1 - i] = res[N - 1 - i][8] = 1; }
 /* Encode Byte mode (4-bit mode 0100, 8-bit len, data, pad 0xEC/0x11) */
 uint8_t cw[DC + EC];
 memset(cw, 0, sizeof cw);
 size_t len = strlen(url);
 if (len > 53) return;
 uint8_t bits[DC * 8];
 int nb = 0;
 for (int b = 3; b >= 0; b--) bits[nb++] = (uint8_t)((4 >> b) & 1);
 for (int b = 7; b >= 0; b--) bits[nb++] = (uint8_t)((len >> b) & 1);
 for (size_t i = 0; i < len; i++) {
  uint8_t c = (uint8_t)url[i];
  for (int b = 7; b >= 0; b--) bits[nb++] = (uint8_t)((c >> b) & 1);
 }
 for (int t = 0; t < 4 && nb < DC * 8; t++) bits[nb++] = 0;
 while (nb % 8 && nb < DC * 8) bits[nb++] = 0;
 for (int i = 0; i < nb / 8; i++) {
  uint8_t v = 0;
  for (int b = 0; b < 8; b++) v = (uint8_t)((v << 1) | bits[i * 8 + b]);
  cw[i] = v;
 }
 for (int i = nb / 8, p = 0; i < DC; i++, p ^= 1) cw[i] = p ? 0x11 : 0xEC;
 /* Reed-Solomon ECC (10 codewords, GF(256) poly 0x11d) */
 static const uint8_t gen[EC + 1] = {1, 29, 196, 111, 163, 112, 74, 10, 105, 105, 139, 132, 151, 32, 134, 26};
 uint8_t gf_exp[512], gf_log[256];
 int x = 1;
 for (int i = 0; i < 255; i++) {
  gf_exp[i] = (uint8_t)x;
  gf_exp[i + 255] = (uint8_t)x;
  gf_log[x] = (uint8_t)i;
  x <<= 1;
  if (x & 0x100) x ^= 0x11d;
 }
 for (int i = 0; i < DC; i++) {
  uint8_t f = (uint8_t)(cw[i] ^ cw[DC]);
  memmove(&cw[DC], &cw[DC + 1], EC - 1);
  cw[DC + EC - 1] = 0;
  if (f) {
   for (int j = 0; j < EC; j++) {
    if (gen[j + 1]) cw[DC + j] ^= gf_exp[gf_log[f] + gf_log[gen[j + 1]]];
   }
  }
 }
 /* Place data + mask 0 ((x+y)%2==0) */
 int bit_idx = 0, total_bits = (DC + EC) * 8, dir = -1, col = N - 1;
 while (col > 0) {
  if (col == 6) col--;
  for (int r = 0; r < N; r++) {
   int y = (dir < 0) ? (N - 1 - r) : r;
   for (int dc = 0; dc < 2; dc++) {
    int cx = col - dc;
    if (!res[y][cx]) {
     int b = (bit_idx < total_bits) ? ((cw[bit_idx >> 3] >> (7 - (bit_idx & 7))) & 1) : 0;
     bit_idx++;
     if (((cx + y) & 1) == 0) b ^= 1;
     m[y][cx] = (uint8_t)b;
    }
   }
  }
  col -= 2;
  dir = -dir;
 }
 /* Format info for ECC-L (01) + Mask 0 (000) -> 0x77C4 */
 static const uint16_t fmt = 0x77C4;
 for (int i = 0; i < 6; i++) m[8][i] = m[N - 1 - i][8] = (fmt >> (14 - i)) & 1;
 m[8][7] = m[N - 7][8] = (fmt >> 8) & 1;
 m[8][8] = m[8][N - 8] = (fmt >> 7) & 1;
 m[7][8] = m[8][N - 7] = (fmt >> 6) & 1;
 for (int i = 0; i < 6; i++) m[5 - i][8] = m[8][N - 6 + i] = (fmt >> (5 - i)) & 1;
 /* Render 4-module white quiet zone + black modules */
 bento_fill_rr(ox - scale * 4, oy - scale * 4, N * scale + scale * 8, N * scale + scale * 8, 4, rgb(255, 255, 255), 255U);
 for (int y = 0; y < N; y++) {
  for (int cx = 0; cx < N; cx++) {
   if (m[y][cx]) bento_fill_rr(ox + cx * scale, oy + y * scale, scale, scale, 0, rgb(0, 0, 0), 255U);
  }
 }
}
static char yt_cast_ip[32] = "";
static char yt_cast_name[64] = "";
static char yt_cast_pending_url[128] = "";
static struct yt_cast_dev yt_cast_devs[16];
static int yt_cast_count;

static void yt_check_vcodec(void) {
 if (yt_vcodec_ready >= 0) return;
 struct stat st;
 yt_vcodec_ready = (stat("/dev/pd10-vcodec", &st) == 0) ? 1 : 0;
}

static void yt_write_request_ex(const char *cmd, const char *arg, const char *cast_ip) {
 yt_play_pending = 0;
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
 if (cast_ip && cast_ip[0]) fprintf(f, "%s\n%s\n%s\n", cmd, arg ? arg : "", cast_ip);
 else fprintf(f, "%s\n%s\n", cmd, arg ? arg : "");
 fclose(f);
 if (rename("/run/pd10/yt-request.tmp", "/run/pd10/yt-request.txt") != 0)
  snprintf(yt_status, sizeof yt_status, "Błąd rename /run/pd10/yt-request.txt");
 else if (!strcmp(cmd, "play")) {
  yt_play_pending = 1;
  yt_playing = 0;
 }
}

static void yt_write_request(const char *cmd, const char *arg) {
 yt_write_request_ex(cmd, arg, yt_cast_ip[0] ? yt_cast_ip : music_cast_key);
}

static void yt_load_cast_devices(void) {
 int n = 0;
 FILE *f = fopen("/run/pd10/cast-devices.txt", "rb");
 if (f) {
  char line[256];
  while (n < 16 && fgets(line, sizeof line, f)) {
   size_t len = strlen(line);
   while (len && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = 0;
   if (!line[0]) continue;
   char *sp = strchr(line, ' ');
   if (!sp) sp = strchr(line, '\t');
   if (sp) {
    *sp++ = 0;
    while (*sp == ' ' || *sp == '\t') sp++;
   }
   if (!line[0]) continue;
   snprintf(yt_cast_devs[n].ip, sizeof yt_cast_devs[n].ip, "%.31s", line);
   snprintf(yt_cast_devs[n].name, sizeof yt_cast_devs[n].name, "%.63s", (sp && *sp) ? sp : line);
   char *suf = strstr(yt_cast_devs[n].name, "._googlecast._tcp");
   if (suf && suf > yt_cast_devs[n].name) *suf = 0;
   n++;
  }
  fclose(f);
 }
 if (n == 0 && !strcmp(music_catalog.kind, "cast")) {
  for (int i = 0; i < music_catalog.count && n < 16; i++) {
   const struct music_row *r = &music_catalog.rows[i];
   if (!r->key[0]) continue;
   snprintf(yt_cast_devs[n].ip, sizeof yt_cast_devs[n].ip, "%.31s", r->key);
   snprintf(yt_cast_devs[n].name, sizeof yt_cast_devs[n].name, "%.63s", r->title[0] ? r->title : r->key);
   n++;
  }
 }
 if (n > 0) yt_cast_loading = 0;
 yt_cast_count = n;
}

static void yt_open_cast_modal(const char *pending_url) {
 char pbuf[128];
 snprintf(pbuf, sizeof pbuf, "%.127s", pending_url ? pending_url : "");
 yt_cast_modal = 1;
 yt_cast_page = 0;
 snprintf(yt_cast_pending_url, sizeof yt_cast_pending_url, "%.127s", pbuf);
 yt_load_cast_devices();
 if (yt_cast_count == 0) {
  yt_cast_loading = 1;
  yt_write_request_ex("discover", "", NULL);
 }
}

static void yt_cast_send_to(const char *ip, const char *name) {
 char ipbuf[32], nbuf[64];
 snprintf(ipbuf, sizeof ipbuf, "%.31s", ip ? ip : "");
 snprintf(nbuf, sizeof nbuf, "%.63s", (name && name[0]) ? name : ipbuf);
 snprintf(yt_cast_ip, sizeof yt_cast_ip, "%.31s", ipbuf);
 snprintf(yt_cast_name, sizeof yt_cast_name, "%.63s", nbuf);
 yt_cast_modal = 0;
 if (yt_cast_pending_url[0]) {
  snprintf(yt_status, sizeof yt_status, "Wysyłanie na %.48s...", yt_cast_name);
  yt_write_request_ex("cast", yt_cast_pending_url, yt_cast_ip);
  yt_cast_pending_url[0] = 0;
 } else {
  snprintf(yt_status, sizeof yt_status, "Odbiornik YouTube: %.48s", yt_cast_name);
 }
}

static void yt_login_modal_render(void) {
 int mx = 222, my = 96, mw = 580, mh = 408;
 bento_fill_rr(0, 0, W, H, 0, rgb(4, 7, 14), 195U);
 bento_fill_rr(mx, my, mw, mh, 18, rgb(18, 22, 34), 255U);
 bento_stroke_rr(mx, my, mw, mh, 18, rgb(229, 9, 20), 220U);
 text(mx + 24, my + 22, "LOGOWANIE DO YOUTUBE", 2, rgb(255, 255, 255));
 text(mx + 24, my + 62, "1. Zeskanuj kod QR lub otwórz:", 1, rgb(180, 192, 212));
 text(mx + 24, my + 86, yt_login_url, 1, rgb(56, 189, 248));
 text(mx + 24, my + 124, "2. Wpisz kod na telefonie / PC:", 1, rgb(180, 192, 212));
 bento_fill_rr(mx + 24, my + 150, 320, 62, 12, rgb(11, 14, 24), 255U);
 bento_stroke_rr(mx + 24, my + 150, 320, 62, 12, rgb(255, 255, 255), 60U);
 text(mx + 44, my + 168, yt_login_code[0] ? yt_login_code : "...", 2, rgb(52, 211, 153));
 text_wrap_clip(mx + 24, my + 234, yt_login_msg[0] ? yt_login_msg : "Oczekiwanie...", 1,
                strcmp(yt_login_state, "OK") == 0 ? rgb(52, 211, 153) : strcmp(yt_login_state, "ERR") == 0 ? rgb(229, 9, 20) : rgb(229, 231, 235),
                32, 3, mx + 24, my + 230, mx + 356, my + 320);
 char qr_url[192];
 if (yt_login_code[0] && !strstr(yt_login_url, "user_code="))
  snprintf(qr_url, sizeof qr_url, "%s%suser_code=%s", yt_login_url, strchr(yt_login_url, '?') ? "&" : "?", yt_login_code);
 else
  snprintf(qr_url, sizeof qr_url, "%s", yt_login_url);
 if (yt_login_code[0] && !strcmp(yt_login_state, "WAIT"))
  yt_qr_draw(mx + 392, my + 116, 5, strlen(qr_url) <= 53 ? qr_url : yt_login_url);
 bento_fill_rr(mx + 24, my + 340, 160, 44, 10, rgb(36, 40, 54), 255U);
 bento_stroke_rr(mx + 24, my + 340, 160, 44, 10, rgb(255, 255, 255), 70U);
 text(mx + 64, my + 353, "ZAMKNIJ", 1, rgb(255, 255, 255));
}

static void yt_login_modal_touch(int x, int y) {
 if (hit(x, y, 246, 436, 160, 44) || !hit(x, y, 222, 96, 580, 408)) {
  if (!strcmp(yt_login_state, "WAIT")) yt_write_request_ex("login_cancel", "", NULL);
  yt_login_modal = 0;
 }
}

static void yt_cast_modal_render(void) {
 uint16_t white = rgb(246, 248, 252), muted = rgb(156, 163, 175);
 uint16_t crimson = rgb(229, 9, 20), mint = rgb(52, 211, 153), sky = rgb(56, 189, 248);
 yt_load_cast_devices();
 bento_fill_rr(0, 0, W, H, 0, rgb(4, 6, 14), 168U);
 bento_glass_elevated(112, 64, 800, 472, 22, rgb(20, 24, 38), rgb(12, 14, 24), 246U,
                      crimson, 130U, rgb(255, 255, 255), 50U);
 text(136, 84, yt_cast_pending_url[0] ? "Gdzie wysłać film YouTube?" : "Wybierz odbiornik Cast (YouTube)", 2, white);
 music_pill_btn(630, 80, 140, 40, "ODŚWIEŻ", 0, 0);
 music_pill_btn(782, 80, 110, 40, "ZAMKNIJ", 0, 0);

 /* Quick row: reuse active Radio/Music Cast device if set */
 int has_radio_cast = (music_cast_key[0] != 0);
 int row_top = 136;
 if (has_radio_cast) {
  const char *rname = music_cast_device[0] ? music_cast_device : music_cast_key;
  int same_sel = !yt_cast_ip[0] || !strcmp(yt_cast_ip, music_cast_key);
  bento_glass(136, row_top, 752, 48, 14, same_sel ? rgb(16, 68, 62) : rgb(26, 32, 48), 230U,
              same_sel ? mint : rgb(148, 163, 184), same_sel ? 180U : 70U);
  bento_dot(160, row_top + 24, 7, mint);
  char qtxt[128];
  snprintf(qtxt, sizeof qtxt, "TAM GDZIE RADIO/MUZYKA: %.44s (%.20s)", rname, music_cast_key);
  text_wrap_clip(178, row_top + 15, qtxt, 1, same_sel ? mint : white, 64, 1, 174, row_top + 6, 876, row_top + 42);
  row_top += 58;
 }

 text(152, row_top, "POMIESZCZENIE / CHROMECAST", 1, muted);
 text(640, row_top, "ADRES IP", 1, muted);
 int list_y = row_top + 22;
 int per_page = has_radio_cast ? 4 : 5;
 const char *active_ip = yt_cast_ip[0] ? yt_cast_ip : music_cast_key;

 if (yt_cast_loading && yt_cast_count == 0) {
  text(152, list_y + 24, "Szukam urządzeń Google Cast w sieci Wi-Fi...", 1, sky);
 } else if (yt_cast_count == 0) {
  text(152, list_y + 24, "Nie znaleziono urządzeń Google Cast. Kliknij ODŚWIEŻ.", 1, muted);
 } else {
  for (int i = 0; i < per_page; i++) {
   int idx = yt_cast_page * per_page + i;
   if (idx >= yt_cast_count) break;
   int ry = list_y + i * 52;
   int sel = active_ip[0] && !strcmp(yt_cast_devs[idx].ip, active_ip);
   bento_glass(136, ry, 752, 46, 14, sel ? rgb(56, 16, 26) : rgb(22, 26, 40), 225U,
               sel ? crimson : rgb(148, 163, 184), sel ? 200U : 60U);
   text_wrap_clip(152, ry + 14, yt_cast_devs[idx].name, 1, sel ? white : rgb(226, 232, 240), 42, 1,
                  148, ry + 6, 625, ry + 40);
   text_wrap_clip(640, ry + 14, yt_cast_devs[idx].ip, 1, sel ? mint : muted, 20, 1,
                  636, ry + 6, 876, ry + 40);
  }
 }

 if (yt_cast_count > per_page) {
  music_pill_btn(136, 480, 150, 40, "POPRZEDNIA", 0, 0);
  music_pill_btn(300, 480, 150, 40, "NASTĘPNA", 0, 0);
 }
 text_wrap_clip(470, 492, "Kliknij urządzenie — nie zmienia głośnika radia.", 1, muted, 48, 1, 466, 482, 896, 520);
}

static void yt_cast_modal_touch(int x, int y) {
 if (hit(x, y, 782, 80, 110, 40) || x < 112 || x >= 912 || y < 64 || y >= 536) {
  yt_cast_modal = 0;
  yt_cast_pending_url[0] = 0;
  return;
 }
 if (hit(x, y, 630, 80, 140, 40)) {
  yt_cast_page = 0;
  yt_cast_loading = 1;
  yt_write_request_ex("discover", "", NULL);
  return;
 }
 int has_radio_cast = (music_cast_key[0] != 0);
 int row_top = 136;
 if (has_radio_cast) {
  if (hit(x, y, 136, row_top, 752, 48)) {
   yt_cast_send_to(music_cast_key, music_cast_device[0] ? music_cast_device : music_cast_key);
   return;
  }
  row_top += 58;
 }
 int list_y = row_top + 22;
 int per_page = has_radio_cast ? 4 : 5;
 if (yt_cast_count > per_page && hit(x, y, 136, 480, 150, 40)) {
  if (yt_cast_page > 0) yt_cast_page--;
  return;
 }
 if (yt_cast_count > per_page && hit(x, y, 300, 480, 150, 40)) {
  if ((yt_cast_page + 1) * per_page < yt_cast_count) yt_cast_page++;
  return;
 }
 for (int i = 0; i < per_page; i++) {
  int idx = yt_cast_page * per_page + i;
  if (idx >= yt_cast_count) break;
  int ry = list_y + i * 52;
  if (hit(x, y, 136, ry, 752, 46)) {
   yt_cast_send_to(yt_cast_devs[idx].ip, yt_cast_devs[idx].name);
   return;
  }
 }
}

static ino_t yt_stat_st_ino, yt_stat_res_ino;
static time_t yt_stat_st_mt, yt_stat_res_mt;
static off_t yt_stat_st_sz, yt_stat_res_sz;
static int yt_stat_inited;

static int yt_ui_busy(void) {
 return yt_cast_loading || yt_login_modal || yt_play_pending ||
        !strncmp(yt_status, "Szukanie", 8) ||
        !strncmp(yt_status, "Wysyłanie", 9) ||
        !strncmp(yt_status, "Pobieranie", 10);
}

static void yt_poll_status(void) {
 struct stat st;
 int read_st = !yt_stat_inited;
 if (stat("/run/pd10/yt-status.txt", &st) == 0) {
  if (st.st_ino != yt_stat_st_ino || st.st_mtime != yt_stat_st_mt || st.st_size != yt_stat_st_sz) {
   yt_stat_st_ino = st.st_ino; yt_stat_st_mt = st.st_mtime; yt_stat_st_sz = st.st_size;
   read_st = 1;
  }
 }
 if (read_st) {
  FILE *f = fopen("/run/pd10/yt-status.txt", "rb");
  if (f) {
   char buf[256];
   if (fgets(buf, sizeof buf, f)) {
    size_t n = strlen(buf);
    while (n && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) buf[--n] = 0;
    if (buf[0]) {
     snprintf(yt_status, sizeof yt_status, "%.191s", buf);
     /* Authoritatively sync playing state from worker status: never show PAUZA when idle/failed. */
     if (!strncmp(yt_status, "Odtwarzanie", 11) || !strncmp(yt_status, "Wznowiono", 9)) {
      yt_playing = 1;
     } else if (!strncmp(yt_status, "Brak", 4) || !strncmp(yt_status, "Błąd", 5) ||
                !strncmp(yt_status, "Nie ", 4) || !strncmp(yt_status, "Timeout", 7) ||
                !strncmp(yt_status, "Zatrzymano", 10) || !strncmp(yt_status, "Wstrzymano", 10) ||
                !strncmp(yt_status, "Najpierw", 8) || !strncmp(yt_status, "Chromecast nie", 14) ||
                !strncmp(yt_status, "Strumień MP4 gotowy", 20) || !strncmp(yt_status, "Znaleziono", 10) ||
                !strncmp(yt_status, "Szukanie", 8) || !strncmp(yt_status, "Wpisz", 5) ||
                !strncmp(yt_status, "Pobieranie", 10) || !strncmp(yt_status, "Wysyłanie", 9) ||
                !strncmp(yt_status, "Ładowanie", 10)) {
      yt_playing = 0;
     }
    }
   }
   if (fgets(buf, sizeof buf, f)) {
    size_t n = strlen(buf);
    while (n && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) buf[--n] = 0;
    if (buf[0]) snprintf(yt_title, sizeof yt_title, "%.191s", buf);
   }
   fclose(f);
  }
 }
 int read_res = !yt_stat_inited;
 int has_res_file = (stat("/run/pd10/yt-results.txt", &st) == 0);
 if (has_res_file) {
  if (st.st_ino != yt_stat_res_ino || st.st_mtime != yt_stat_res_mt || st.st_size != yt_stat_res_sz) {
   yt_stat_res_ino = st.st_ino; yt_stat_res_mt = st.st_mtime; yt_stat_res_sz = st.st_size;
   read_res = 1;
  }
 } else if (yt_stat_res_ino != 0 || yt_list_count > 0) {
  yt_stat_res_ino = 0; yt_stat_res_mt = 0; yt_stat_res_sz = 0;
  read_res = 1;
 }
 yt_stat_inited = 1;
 if (!read_res) return;
 FILE *rf = has_res_file ? fopen("/run/pd10/yt-results.txt", "rb") : NULL;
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

static uint16_t yt_bg_cache[W * H];
static int yt_bg_ready;
static void yt_cinema_bg(void) {
#ifdef PD10_GPU_DL_H
 if (gpu_dl_active()) { gpu_dl_bg_mesh(3); return; }
#endif
 if (!yt_bg_ready) {
  for (int y = 0; y < H; y++) {
   unsigned r = 8U + (unsigned)(y * 5 / H);
   unsigned g = 9U + (unsigned)(y * 6 / H);
   unsigned b = 13U + (unsigned)(y * 10 / H);
   bento_span_fill(yt_bg_cache + y * W, W, rgb(r, g, b));
  }
  yt_bg_ready = 1;
 }
 memcpy(pixels, yt_bg_cache, sizeof yt_bg_cache);
}

/* Cached RGB565 thumbnails in RAM (avoids 760 fseek+fread & 370k divisions per frame). */
#define YT_CARD_TW 232
#define YT_CARD_TH 126
#define YT_HERO_TW 490
#define YT_HERO_TH 124
struct yt_thumb_slot {
 ino_t ino;
 time_t mtime;
 int valid;
 uint16_t px[YT_CARD_TW * YT_CARD_TH];
};
static struct yt_thumb_slot yt_card_cache[4];
static struct {
 ino_t ino;
 time_t mtime;
 int valid;
 int src_slot;
 uint16_t px[YT_HERO_TW * YT_HERO_TH];
} yt_hero_cache;
static ino_t yt_poll_login_ino;
static ino_t yt_poll_st_ino, yt_poll_res_ino, yt_poll_cast_ino;
static time_t yt_poll_st_mt, yt_poll_res_mt, yt_poll_cast_mt;
static off_t yt_poll_st_sz, yt_poll_res_sz;

static int yt_ui_poll_dirty(void) {
 struct stat st;
 int ch = 0;
 if (stat("/run/pd10/yt-login.txt", &st) == 0 && st.st_ino != yt_poll_login_ino) {
  yt_poll_login_ino = st.st_ino;
  yt_poll_login_file();
  ch = 1;
 }
 if (yt_login_modal && yt_login_ok_at) {
  yt_poll_login_file();
  ch = 1;
 }
 if (yt_play_pending) {
  yt_poll_status();
  if (strncmp(yt_status, "Uruchamianie", 12)) {
   yt_play_pending = 0;
   if (!strcmp(yt_status, "Przekazano film do odtwarzacza") && !mp_active)
    media_player_open_now("yt", "video", yt_title);
   ch = 1;
  }
 }
 if (stat("/run/pd10/yt-status.txt", &st) == 0) {
  if (st.st_ino != yt_poll_st_ino || st.st_mtime != yt_poll_st_mt || st.st_size != yt_poll_st_sz) {
   yt_poll_st_ino = st.st_ino; yt_poll_st_mt = st.st_mtime; yt_poll_st_sz = st.st_size; ch = 1;
  }
 }
 if (stat("/run/pd10/yt-results.txt", &st) == 0) {
  if (st.st_ino != yt_poll_res_ino || st.st_mtime != yt_poll_res_mt || st.st_size != yt_poll_res_sz) {
   yt_poll_res_ino = st.st_ino; yt_poll_res_mt = st.st_mtime; yt_poll_res_sz = st.st_size; ch = 1;
  }
 } else if (yt_poll_res_ino) { yt_poll_res_ino = 0; yt_poll_res_mt = 0; yt_poll_res_sz = 0; ch = 1; }
 if (yt_cast_modal && stat("/run/pd10/cast-devices.txt", &st) == 0) {
  if (st.st_ino != yt_poll_cast_ino || st.st_mtime != yt_poll_cast_mt) {
   yt_poll_cast_ino = st.st_ino; yt_poll_cast_mt = st.st_mtime; ch = 1;
  }
 }
 for (int i = 0; i < 4; i++) {
  char ppath[48];
  snprintf(ppath, sizeof ppath, "/run/pd10/yt-thumb-%d.ppm", i);
  if (stat(ppath, &st) == 0 && st.st_size == 1843216) {
   if (!yt_card_cache[i].valid || st.st_ino != yt_card_cache[i].ino || st.st_mtime != yt_card_cache[i].mtime) ch = 1;
  }
 }
 return ch;
}

static int yt_load_ppm_scaled(const char *ppm_path, uint16_t *dst_buf, int cw, int ch, int hero_vignette, ino_t *out_ino, time_t *out_mt) {
 struct stat st;
 if (stat(ppm_path, &st) != 0 || st.st_size != 1843216) return 0;
 if (*out_ino == st.st_ino && *out_mt == st.st_mtime) return 1;
 FILE *f = fopen(ppm_path, "rb");
 if (!f) return 0;
 char hdr[16];
 if (fread(hdr, 1, 16, f) != 16 || memcmp(hdr, "P6\n1024 600\n255\n", 16) != 0) {
  fclose(f);
  return 0;
 }
 unsigned char row[W * 3];
 uint32_t step_x = ((uint32_t)W << 16) / (uint32_t)cw;
 uint32_t step_y = ((uint32_t)H << 16) / (uint32_t)ch;
 int cur_src_y = -1;
 uint32_t acc_y = 0;
 for (int dy = 0; dy < ch; dy++) {
  int want_y = (int)(acc_y >> 16);
  acc_y += step_y;
  if (want_y >= H) want_y = H - 1;
  if (want_y != cur_src_y) {
   if (want_y > cur_src_y + 1) {
    if (fseek(f, 16L + (long)want_y * (long)(W * 3), SEEK_SET) != 0) break;
   }
   if (fread(row, 1, sizeof row, f) != sizeof row) break;
   cur_src_y = want_y;
  }
  uint16_t *dst = dst_buf + dy * cw;
  unsigned y_keep = 255U;
  if (hero_vignette && dy > ch * 62 / 100) {
   unsigned t = (unsigned)((dy - ch * 62 / 100) * 180 / (ch - ch * 62 / 100 + 1));
   y_keep = t < 200U ? (255U - t) : 55U;
  } else if (!hero_vignette && dy > ch * 72 / 100) {
   y_keep = 165U;
  }
  uint32_t acc_x = 0;
  for (int dx = 0; dx < cw; dx++) {
   int src_x = (int)(acc_x >> 16);
   acc_x += step_x;
   unsigned r = row[src_x * 3], g = row[src_x * 3 + 1], b = row[src_x * 3 + 2];
   unsigned keep = y_keep;
   if (hero_vignette) {
    if (dx < cw * 30 / 100) {
     keep = (keep * 32U) / 255U;
    } else if (dx < cw * 64 / 100) {
     unsigned ramp = 32U + (unsigned)((dx - cw * 30 / 100) * 223 / (cw * 34 / 100 + 1));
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
 *out_ino = st.st_ino;
 *out_mt = st.st_mtime;
 return 1;
}

static int yt_draw_hero_cached(int slot, int sx, int sy, int sw, int sh) {
 char ppath[48];
 if (slot >= 0 && slot < 4) snprintf(ppath, sizeof ppath, "/run/pd10/yt-thumb-%d.ppm", slot);
 else snprintf(ppath, sizeof ppath, "/run/pd10/yt-thumb.ppm");
 if (yt_hero_cache.src_slot != slot) { yt_hero_cache.ino = 0; yt_hero_cache.mtime = 0; yt_hero_cache.valid = 0; yt_hero_cache.src_slot = slot; }
 yt_hero_cache.valid = yt_load_ppm_scaled(ppath, yt_hero_cache.px, YT_HERO_TW, YT_HERO_TH, 1, &yt_hero_cache.ino, &yt_hero_cache.mtime);
 if (!yt_hero_cache.valid && slot >= 0) {
  yt_hero_cache.valid = yt_load_ppm_scaled("/run/pd10/yt-thumb.ppm", yt_hero_cache.px, YT_HERO_TW, YT_HERO_TH, 1, &yt_hero_cache.ino, &yt_hero_cache.mtime);
 }
 if (!yt_hero_cache.valid) return 0;
#ifdef PD10_GPU_DL_H
 if (gpu_dl_active()) {
  uint32_t gen = (uint32_t)(yt_hero_cache.ino ^ ((uint32_t)yt_hero_cache.mtime << 16) ^ ((uint32_t)(slot + 7) << 24));
  if (!gen) gen = 1U;
  gpu_dl_publish_image(GPU_IMG_YT_HERO, YT_HERO_TW, YT_HERO_TH, yt_hero_cache.px, gen);
  gpu_dl_image_clip(GPU_IMG_YT_HERO, sx, sy, sw, sh, 0, 0xffffffffU, sx, sy, sx + sw, sy + sh);
  return 1;
 }
#endif
 /* Fast 2x integer blit from 490x124 cache to 980x248 hero area (zero divisions!) */
 for (int dy = 0; dy < sh; dy++) {
  int py = sy + dy;
  if (py < 0 || py >= H) continue;
  int cy = (dy >> 1);
  if (cy >= YT_HERO_TH) cy = YT_HERO_TH - 1;
  const uint16_t *src = yt_hero_cache.px + cy * YT_HERO_TW;
  uint16_t *dst = pixels + py * W + sx;
  for (int dx = 0; dx < sw; dx++) {
   int cx = (dx >> 1);
   if (cx >= YT_HERO_TW) cx = YT_HERO_TW - 1;
   dst[dx] = src[cx];
  }
 }
 return 1;
}

static int yt_draw_card_cached(int slot, int sx, int sy) {
 if (slot < 0 || slot >= 4) return 0;
 char ppath[48];
 snprintf(ppath, sizeof ppath, "/run/pd10/yt-thumb-%d.ppm", slot);
 yt_card_cache[slot].valid = yt_load_ppm_scaled(ppath, yt_card_cache[slot].px, YT_CARD_TW, YT_CARD_TH, 0,
                                                &yt_card_cache[slot].ino, &yt_card_cache[slot].mtime);
 if (!yt_card_cache[slot].valid) return 0;
#ifdef PD10_GPU_DL_H
 if (gpu_dl_active()) {
  uint32_t gen = (uint32_t)(yt_card_cache[slot].ino ^ ((uint32_t)yt_card_cache[slot].mtime << 16) ^ ((uint32_t)(slot + 1) << 24));
  if (!gen) gen = 1U;
  gpu_dl_publish_image(GPU_IMG_YT_CARD0 + slot, YT_CARD_TW, YT_CARD_TH, yt_card_cache[slot].px, gen);
  gpu_dl_image_clip(GPU_IMG_YT_CARD0 + slot, sx, sy, YT_CARD_TW, YT_CARD_TH, 0, 0xffffffffU,
                    sx, sy, sx + YT_CARD_TW, sy + YT_CARD_TH);
  return 1;
 }
#endif
 for (int dy = 0; dy < YT_CARD_TH; dy++) {
  int py = sy + dy;
  if (py < 0 || py >= H) continue;
  memcpy(pixels + py * W + sx, yt_card_cache[slot].px + dy * YT_CARD_TW, (size_t)YT_CARD_TW * 2U);
 }
 return 1;
}

/* Shared cached PPM helper (used by ha-ui.h camera preview as well). */
static int yt_draw_ppm_box(const char *ppm_path, int sx, int sy, int sw, int sh, int hero_vignette) {
 static ino_t ext_ino;
 static time_t ext_mt;
 static char ext_path[64];
 static uint16_t ext_px[YT_HERO_TW * YT_HERO_TH];
 if (strcmp(ext_path, ppm_path) != 0) {
  ext_ino = 0; ext_mt = 0;
  snprintf(ext_path, sizeof ext_path, "%.63s", ppm_path);
 }
 if (!yt_load_ppm_scaled(ppm_path, ext_px, YT_HERO_TW, YT_HERO_TH, hero_vignette, &ext_ino, &ext_mt))
  return 0;
#ifdef PD10_GPU_DL_H
 if (gpu_dl_active()) {
  uint32_t gen = (uint32_t)(ext_ino ^ ((uint32_t)ext_mt << 16) ^ 0x55a50000U);
  if (!gen) gen = 1U;
  gpu_dl_publish_image(GPU_IMG_YT_HERO, YT_HERO_TW, YT_HERO_TH, ext_px, gen);
  gpu_dl_image_clip(GPU_IMG_YT_HERO, sx, sy, sw, sh, 0, 0xffffffffU, sx, sy, sx + sw, sy + sh);
  return 1;
 }
#endif
 uint32_t step_x = ((uint32_t)YT_HERO_TW << 16) / (uint32_t)(sw > 0 ? sw : 1);
 uint32_t step_y = ((uint32_t)YT_HERO_TH << 16) / (uint32_t)(sh > 0 ? sh : 1);
 uint32_t ay = 0;
 for (int dy = 0; dy < sh; dy++) {
  int py = sy + dy;
  int cy = (int)(ay >> 16);
  ay += step_y;
  if (py < 0 || py >= H) continue;
  if (cy >= YT_HERO_TH) cy = YT_HERO_TH - 1;
  const uint16_t *src = ext_px + cy * YT_HERO_TW;
  uint16_t *dst = pixels + py * W + sx;
  uint32_t ax = 0;
  for (int dx = 0; dx < sw; dx++) {
   int px = sx + dx;
   int cx = (int)(ax >> 16);
   ax += step_x;
   if (px < 0 || px >= W) continue;
   if (cx >= YT_HERO_TW) cx = YT_HERO_TW - 1;
   dst[dx] = src[cx];
  }
 }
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
 char qbuf[192];
 snprintf(qbuf, sizeof qbuf, "%.191s", q);
 yt_list_count = 0;
 yt_has_results = 0;
 yt_selected = -1;
 yt_title[0] = 0;
 (void)unlink("/run/pd10/yt-results.txt");
 snprintf(yt_query, sizeof yt_query, "%.191s", qbuf);
 snprintf(yt_status, sizeof yt_status, "Szukanie na YouTube: %.140s...", qbuf);
 yt_write_request("search", qbuf);
 yt_keyboard = 0;
}

static void yt_ui_render(void) {
 uint16_t white = rgb(246, 248, 252), muted = rgb(156, 163, 175);
 uint16_t crimson = rgb(229, 9, 20), mint = rgb(52, 211, 153), dark = rgb(12, 14, 20);
 /* Ultra-fast dirty-rect path while typing on YouTube keyboard (< 1 ms, 4% of screen). */
 int yt_allow_partial = 1;
#ifdef PD10_GPU_DL_H
 if (gpu_dl_active()) yt_allow_partial = 0;
#endif
 if (yt_allow_partial && yt_keyboard && yt_kb_drawn && yt_kb_text_only) {
  yt_kb_text_only = 0;
  bento_fill_rr(34, 78, 954, 52, 0, rgb(14, 16, 24), 255U);
  text_wrap_clip(40, 88, yt_query[0] ? yt_query : "Wpisz nazwę filmu, kanału lub link YouTube...", 2,
                 yt_query[0] ? white : muted, 46, 1, 36, 82, 980, 128);
#ifdef NANO_BENTO_UI_H
  ui_dirty_set(34, 78, 954, 52);
#endif
  return;
 }
 yt_check_vcodec();
 yt_poll_status();
 yt_cinema_bg();

#ifdef PD10_SGX_LIVE_METRICS
 sgx_mesa_rect(0, 0, W, 58, 0xeb08090eU);
 sgx_mesa_rect(672, 10, 104, 38, 0xffe50914U);
#endif

 /* Translucent Netflix Cinema Top Navigation Bar (aligned to 18..1006 grid, cy=29) */
 bento_fill_rr(0, 0, W, 58, 0, rgb(8, 9, 14), 235U);
 bento_hline(0, 57, W, rgb(255, 255, 255), 24U);

 /* Back to Home (18..122) */
 bento_fill_rr(18, 10, 104, 38, 19, rgb(24, 27, 38), 245U);
 bento_stroke_rr(18, 10, 104, 38, 19, rgb(255, 255, 255), 34U);
 text(30, 21, "← PULPIT", 1, white);

 /* Brand Wordmark (132..304) */
 yt_draw_logo(132, 16);
 text(178, 16, "YOUTUBE", 2, white);

 /* Sleek Search Pill (316..662) */
 bento_fill_rr(316, 10, 346, 38, 19, rgb(20, 23, 33), 255U);
 bento_stroke_rr(316, 10, 346, 38, 19, yt_keyboard ? crimson : rgb(255, 255, 255), yt_keyboard ? 180U : 38U);
 yt_draw_loupe(334, 29, yt_keyboard ? crimson : muted);
 text_wrap_clip(350, 21, yt_query[0] ? yt_query : "Szukaj filmów, muzyki, URL...", 1,
                yt_query[0] ? white : muted, 30, 1, 348, 14, 654, 44);

 /* Primary Red Search Button (672..776) */
 bento_fill_rr(672, 10, 104, 38, 19, crimson, 255U);
 text(694, 21, "SZUKAJ", 1, white);

 /* Cast & VCODEC Compact Status (786..920 and 930..1006) */
 {
  const char *cname = yt_cast_name[0] ? yt_cast_name : (music_cast_device[0] ? music_cast_device : "");
  char clbl[32];
  if (cname[0]) snprintf(clbl, sizeof clbl, "CAST: %.7s", cname);
  else snprintf(clbl, sizeof clbl, "CAST NA TV");
  bento_fill_rr(786, 10, 134, 38, 19, cname[0] ? rgb(20, 44, 52) : rgb(28, 32, 46), 245U);
  bento_stroke_rr(786, 10, 134, 38, 19, cname[0] ? mint : rgb(255, 255, 255), cname[0] ? 150U : 42U);
  int cw = text_cols(clbl) * 10;
  int cx = 786 + (134 - cw) / 2;
  if (cx < 794) cx = 794;
  text_wrap_clip(cx, 21, clbl, 1, cname[0] ? mint : white, 12, 1, 792, 14, 914, 44);
 }

 bento_fill_rr(930, 10, 76, 38, 19, yt_vcodec_ready ? rgb(14, 48, 40) : rgb(30, 24, 36), 245U);
 bento_dot(944, 29, 4, yt_vcodec_ready ? mint : muted);
 text(954, 21, yt_quality_lbl[yt_quality_idx], 1, yt_vcodec_ready ? mint : white);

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
  yt_kb_drawn = 1;
  yt_kb_text_only = 0;
  return;
 }
 yt_kb_drawn = 0;
 yt_kb_text_only = 0;

 /* Netflix Full-Bleed Hero Billboard (x=18..1006, y=68..324, 988x256) */
 int hx = 18, hy = 68, hw = 988, hh = 256;
#ifdef PD10_SGX_LIVE_METRICS
 sgx_mesa_rect(hx, hy, hw, hh, 0xff140e18U);
 sgx_mesa_rect(hx + 26, hy + 194, 174, 44, yt_playing ? 0xffe50914U : 0xfff6f8fcU);
#endif
 bento_fill_rr_grad(hx, hy, hw, hh, 18, rgb(28, 14, 24), rgb(12, 14, 22), 255U);
 int drew_hero = yt_draw_hero_cached(yt_selected, hx + 4, hy + 4, hw - 8, hh - 8);
 if (!drew_hero) {
  /* Atmospheric cinema glow rings on right side when thumbnail not yet fetched */
  bento_dot(hx + hw - 220, hy + 124, 108, rgb(42, 16, 28));
  bento_dot(hx + hw - 220, hy + 124, 76, rgb(64, 18, 34));
  bento_dot(hx + hw - 220, hy + 124, 44, crimson);
  yt_draw_play_glyph(hx + hw - 220, hy + 124, 14, yt_playing, white);
 }
 bento_stroke_rr(hx, hy, hw, hh, 18, yt_playing ? crimson : rgb(255, 255, 255), yt_playing ? 175U : 44U);

 /* Hero Metadata Badges */
 {
  const char *blbl = yt_playing ? "● GRA NA TV" : (yt_has_results ? "● WYNIK YT" : "● YOUTUBE");
  int bw = text_cols(blbl) * 10 + 24;
  if (bw < 120) bw = 120;
  bento_fill_rr(hx + 26, hy + 20, bw, 24, 12, yt_playing ? mint : crimson, 255U);
  text(hx + 38, hy + 24, blbl, 1, yt_playing ? dark : white);
  char hbadge[24] = "HD";
  if (yt_selected >= 0 && yt_selected < yt_list_count) yt_extract_badge(yt_list[yt_selected].channel, hbadge, sizeof hbadge);
  int bx = hx + 26 + bw + 10;
  int hbw = text_cols(hbadge) * 10 + 28;
  if (hbw < 64) hbw = 64;
  bento_fill_rr(bx, hy + 20, hbw, 24, 12, rgb(28, 32, 44), 225U);
  bento_stroke_rr(bx, hy + 20, hbw, 24, 12, rgb(255, 255, 255), 54U);
  text(bx + (hbw - text_cols(hbadge) * 10) / 2, hy + 24, hbadge, 1, white);
 }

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
 text(hx + 74, hy + 207, yt_playing ? "PAUZA" : "ODTWÓRZ", 1, yt_playing ? white : dark);

 bento_fill_rr(hx + 212, hy + 194, 162, 44, 10, rgb(36, 40, 54), 225U);
 bento_stroke_rr(hx + 212, hy + 194, 162, 44, 10, rgb(255, 255, 255), 70U);
 text(hx + 243, hy + 207, "CAST NA TV", 1, white);

 bento_fill_rr(hx + 386, hy + 194, 114, 44, 10, rgb(28, 31, 42), 215U);
 bento_stroke_rr(hx + 386, hy + 194, 114, 44, 10, rgb(255, 255, 255), 50U);
 {
  const char *slbl = yt_playing ? "■ STOP" : "SZUKAJ";
  text(hx + 386 + (114 - text_cols(slbl) * 10) / 2, hy + 207, slbl, 1, white);
 }

 bento_fill_rr(hx + 512, hy + 194, 114, 44, 10, strcmp(yt_login_state, "OK") == 0 ? rgb(20, 83, 45) : rgb(36, 40, 54), 225U);
 bento_stroke_rr(hx + 512, hy + 194, 114, 44, 10, rgb(255, 255, 255), 70U);
 {
  const char *llbl = strcmp(yt_login_state, "OK") == 0 ? "KONTO OK" : !strcmp(yt_login_state, "SAVED") ? "KONTO" : "ZALOGUJ";
  text(hx + 512 + (114 - text_cols(llbl) * 10) / 2, hy + 207, llbl, 1, white);
 }

 /* Sleek Live Accent Line at bottom of Hero only when actually playing */
 if (yt_playing) {
  bento_fill_rr(hx + 16, hy + hh - 8, hw - 32, 4, 2, crimson, 220U);
  if (yt_progress > 0 && yt_progress <= 100) {
   int pw = ((hw - 32) * yt_progress) / 100;
   if (pw > 8) bento_fill_rr(hx + 16, hy + hh - 8, pw, 4, 2, mint, 255U);
  }
 }

 /* Section Header + Quick Netflix Genre Chips (y=334..368, flush 18..1006) */
 text(18, 343, yt_has_results ? "WYNIKI WYSZUKIWANIA" : "POLECANE DLA CIEBIE", 1, white);
 static const char *const chips[4] = {"LO-FI", "MUZYKA", "4K NATURA", "WIADOMOŚCI"};
 for (int i = 0; i < 4; i++) {
  int cx = 456 + i * 140;
  int tx = cx + (130 - text_cols(chips[i]) * 10) / 2;
  if (tx < cx + 8) tx = cx + 8;
  bento_fill_rr(cx, 336, 130, 30, 15, rgb(22, 25, 36), 245U);
  bento_stroke_rr(cx, 336, 130, 30, 15, rgb(255, 255, 255), 42U);
  text_wrap_clip(tx, 343, chips[i], 1, rgb(229, 231, 235), 12, 1, cx + 6, 338, cx + 124, 364);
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
   static const uint16_t fb_top[4] = {0x9884, 0x19e8, 0x414a, 0x2229};
   if (!yt_draw_card_cached(i, rx + 2, ry + 2)) {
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
   text_wrap_clip(rx + 10, ry + 134, yt_list[i].title, 1, white, 21, 2, rx + 8, ry + 132, rx + rw - 8, ry + 172);
   text_wrap_clip(rx + 10, ry + 174, yt_list[i].channel, 1, sel ? crimson : muted, 21, 1, rx + 8, ry + 172, rx + rw - 8, ry + 194);

   /* Netflix Crimson Selection Focus Frame */
   bento_stroke_rr(rx, ry, rw, rh, 14, sel ? crimson : rgb(255, 255, 255), sel ? 235U : 34U);
   if (sel) bento_fill_rr(rx + 18, ry + rh - 4, rw - 36, 4, 2, crimson, 255U);
  }
 }
 if (yt_login_modal) { yt_poll_login_file(); yt_login_modal_render(); }
 if (yt_cast_modal) yt_cast_modal_render();
}

static void yt_ui_touch(int x, int y) {
 if (yt_login_modal) { yt_login_modal_touch(x, y); return; }
 if (yt_cast_modal) { yt_cast_modal_touch(x, y); return; }
 if (hit(x, y, 930, 10, 76, 38)) {
  yt_quality_idx = (yt_quality_idx + 1) % 3;
  FILE *qf = fopen("/run/pd10/yt-quality.tmp", "wb");
  if (qf) {
   fprintf(qf, "%d\n", yt_quality_w[yt_quality_idx]);
   if (fclose(qf) == 0) (void)rename("/run/pd10/yt-quality.tmp", "/run/pd10/yt-quality.txt");
   else (void)unlink("/run/pd10/yt-quality.tmp");
  }
  return;
 }
 /* Top bar */
 if (hit(x, y, 18, 10, 104, 38)) { desktop_page = 0; yt_keyboard = 0; yt_kb_drawn = 0; yt_kb_text_only = 0; yt_cast_modal = 0; return; }
 if (hit(x, y, 316, 10, 346, 38)) { yt_keyboard = 1; yt_kb_drawn = 0; yt_kb_text_only = 0; return; }
 if (hit(x, y, 672, 10, 104, 38)) { yt_kb_drawn = 0; yt_kb_text_only = 0; yt_trigger_search(yt_query); return; }
 if (hit(x, y, 786, 10, 134, 38)) {
  const char *target = (yt_selected >= 0 && yt_selected < yt_list_count) ? yt_list[yt_selected].url : yt_query;
  yt_keyboard = 0; yt_kb_drawn = 0; yt_kb_text_only = 0;
  yt_open_cast_modal(target);
  return;
 }

 if (yt_keyboard) {
  if (hit(x, y, 36, 512, 168, 44)) { yt_keyboard = 0; yt_kb_drawn = 0; yt_kb_text_only = 0; return; }
  if (y >= 152 && y < 368) {
   int km = yt_kb_mode == 2 ? 2 : 0;
   int row = (y - 152) / 54;
   if (row >= 0 && row < 4) {
    const char *keys = key_rows[km][row];
    int n = (int)strlen(keys), start = (W - 88 * n) / 2;
    if (x >= start && x < start + n * 88 && (x - start) % 88 < 82 && (y - 152) % 54 < 46) {
     size_t len = strlen(yt_query);
     if (len + 1 < sizeof yt_query) { yt_query[len] = keys[(x - start) / 88]; yt_query[len + 1] = 0; yt_kb_text_only = 1; }
    }
   }
   return;
  }
  if (hit(x, y, 36, 382, 128, 48)) { yt_kb_mode = yt_kb_mode == 2 ? 0 : 2; yt_kb_drawn = 0; yt_kb_text_only = 0; }
  else if (hit(x, y, 176, 382, 210, 48)) {
   size_t len = strlen(yt_query);
   if (len + 1 < sizeof yt_query) { yt_query[len] = ' '; yt_query[len + 1] = 0; yt_kb_text_only = 1; }
  } else if (hit(x, y, 398, 382, 120, 48)) {
   size_t len = strlen(yt_query);
   if (len) { yt_query[len - 1] = 0; yt_kb_text_only = 1; }
  } else if (hit(x, y, 530, 382, 126, 48)) {
   yt_query[0] = 0; yt_kb_text_only = 1;
  } else if (hit(x, y, 668, 382, 154, 48)) {
   yt_kb_drawn = 0; yt_kb_text_only = 0;
   yt_trigger_search(yt_query);
  } else if (hit(x, y, 834, 382, 150, 48)) {
   if (yt_query[0]) {
    yt_playing = 0;
    snprintf(yt_title, sizeof yt_title, "%.191s", yt_query);
    yt_keyboard = 0; yt_kb_drawn = 0; yt_kb_text_only = 0;
    snprintf(yt_status, sizeof yt_status, "Uruchamianie filmu (szukanie strumienia)...");
    yt_write_request("play", yt_query);
   }
  }
  return;
 }

 /* Hero Billboard CTAs (hx=18, hy=68 -> buttons at y=262, h=44) */
 if (hit(x, y, 44, 262, 174, 44)) {
  const char *target = (yt_selected >= 0 && yt_selected < yt_list_count) ? yt_list[yt_selected].url : yt_query;
  if (yt_playing) {
   yt_playing = 0;
   snprintf(yt_status, sizeof yt_status, "Wstrzymano");
   yt_write_request("pause", target);
  } else if (!target[0]) {
   snprintf(yt_status, sizeof yt_status, "Najpierw wyszukaj lub wybierz film.");
   yt_keyboard = 1;
  } else {
   snprintf(yt_status, sizeof yt_status, "Uruchamianie filmu (szukanie strumienia)...");
   yt_write_request("play", target);
  }
  return;
 }
 if (hit(x, y, 230, 262, 162, 44)) {
  const char *target = (yt_selected >= 0 && yt_selected < yt_list_count) ? yt_list[yt_selected].url : yt_query;
  if (target[0]) {
   yt_open_cast_modal(target);
  } else {
   snprintf(yt_status, sizeof yt_status, "Najpierw wybierz film lub użyj SZUKAJ.");
  }
  return;
 }
 if (hit(x, y, 404, 262, 114, 44)) {
  if (yt_playing) {
   yt_playing = 0;
   snprintf(yt_status, sizeof yt_status, "Zatrzymano");
   yt_write_request("stop", "");
  } else {
   yt_keyboard = 1;
  }
  return;
 }
 if (hit(x, y, 530, 262, 114, 44)) {
  /* Ignore a stale OK or code from a previous device authorization. */
  (void)unlink("/run/pd10/yt-login.txt");
  yt_poll_login_ino = 0;
  yt_login_modal = 1;
  yt_login_ok_at = 0;
  snprintf(yt_login_state, sizeof yt_login_state, "WAIT");
  yt_login_code[0] = 0;
  snprintf(yt_login_msg, sizeof yt_login_msg, "Pobieranie kodu...");
  snprintf(yt_status, sizeof yt_status, "Logowanie do YouTube...");
  yt_write_request("login_start", "");
  if (!strncmp(yt_status, "Błąd", 5)) yt_login_modal = 0;
  return;
 }

 /* Quick Genre Search Chips (y=336..366) */
 static const char *const chip_queries[4] = {
  "lofi hip hop radio", "najnowsze hity muzyka", "4k nature relax hdr", "wiadomosci polska na zywo"
 };
 for (int i = 0; i < 4; i++) {
  if (hit(x, y, 456 + i * 140, 336, 130, 30)) {
   yt_trigger_search(chip_queries[i]);
   return;
  }
 }

 /* Horizontal 4-Card 16:9 Poster Rail (y=376..574) */
 for (int i = 0; i < yt_list_count && i < 4; i++) {
  if (hit(x, y, 18 + i * 250, 376, 236, 198)) {
   if (yt_selected == i) {
    /* Second tap on selected card: launch shared local vcodec media player */
    snprintf(yt_status, sizeof yt_status, "Uruchamianie: %.71s...", yt_list[i].title);
    yt_write_request("play", yt_list[i].url);
   } else {
    yt_selected = i;
    snprintf(yt_title, sizeof yt_title, "%.71s", yt_list[i].title);
    if (!yt_playing)
     snprintf(yt_status, sizeof yt_status, "Wybrano film — kliknij ODTWÓRZ lub CAST NA TV");
   }
   return;
  }
 }
}

#endif
