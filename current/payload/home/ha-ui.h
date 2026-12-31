#ifndef PD10_HA_UI_H
#define PD10_HA_UI_H

/* Fullscreen Home Assistant Cinema Dashboard (desktop_page == -1), Netflix / Smart-TV aesthetic. */

#define HA_UI_MAX_ITEMS 12

struct ha_entity {
 char id[64];
 char name[64];
 char state[52];
 int is_on;
 int is_sensor;
 int is_camera;
};

static char ha_host[96] = "pliki";
static char ha_port[12] = "8123";
static char ha_status[192] = "Host: pliki:8123 — kliknij ODŚWIEŻ (token HA w panelu WWW lub SD)";
static int ha_status_err;
static int ha_host_override;
static struct ha_entity ha_items[HA_UI_MAX_ITEMS];
static int ha_count;
static int ha_filter; /* 0 = Wszystkie, 1 = Kamery, 2 = Światła/Sterowanie, 3 = Czujniki */
static int ha_page;
static int ha_cam_active;
static char ha_cam_id[64];
static char ha_cam_name[64];
static time_t ha_cam_next_poll;
static int ha_hero_cam_requested;

static void ha_write_request(const char *cmd, const char *entity_id) {
 FILE *sf = fopen("/run/pd10/ha-status.tmp", "wb");
 if (sf) {
  fprintf(sf, "%s\n", ha_status);
  fclose(sf);
  (void)rename("/run/pd10/ha-status.tmp", "/run/pd10/ha-status.txt");
 }
 FILE *f = fopen("/run/pd10/ha-request.tmp", "wb");
 if (!f) {
  snprintf(ha_status, sizeof ha_status, "Błąd zapisu /run/pd10/ha-request.txt");
  ha_status_err = 1;
  return;
 }
 fprintf(f, "%s\n%s\n%s\n%s\n", cmd, ha_host, ha_port, entity_id ? entity_id : "");
 fclose(f);
 (void)rename("/run/pd10/ha-request.tmp", "/run/pd10/ha-request.txt");
}

static void ha_poll_host_and_status(void) {
 if (!ha_host_override) {
  FILE *hf = fopen("/run/pd10/ha-host.txt", "rb");
  if (hf) {
   char line[128];
   if (fgets(line, sizeof line, hf)) {
    size_t n = strlen(line);
    while (n && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = 0;
    char *colon = strchr(line, ':');
    if (colon && colon > line && colon[1]) {
     *colon++ = 0;
     snprintf(ha_host, sizeof ha_host, "%.95s", line);
     snprintf(ha_port, sizeof ha_port, "%.8s", colon);
    }
   }
   fclose(hf);
  }
 }
 FILE *sf = fopen("/run/pd10/ha-status.txt", "rb");
 if (sf) {
  char line[256];
  if (fgets(line, sizeof line, sf)) {
   size_t n = strlen(line);
   while (n && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = 0;
   if (line[0]) {
    snprintf(ha_status, sizeof ha_status, "%.191s", line);
    ha_status_err = (strstr(line, "Błąd") != NULL || strstr(line, "HTTP 4") != NULL ||
                     strstr(line, "HTTP 5") != NULL || strstr(line, "Timeout") != NULL);
   }
  }
  fclose(sf);
 }
}

static void ha_poll_states(void) {
 ha_poll_host_and_status();
 FILE *f = fopen("/run/pd10/ha-states.txt", "rb");
 if (!f) return;
 char line[256];
 int idx = 0;
 while (idx < HA_UI_MAX_ITEMS && fgets(line, sizeof line, f)) {
  size_t n = strlen(line);
  while (n && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = 0;
  char *p1 = strchr(line, '|');
  char *p2 = p1 ? strchr(p1 + 1, '|') : NULL;
  if (!p1 || !p2) continue;
  *p1++ = 0;
  *p2++ = 0;
  snprintf(ha_items[idx].id, sizeof ha_items[idx].id, "%.63s", line);
  snprintf(ha_items[idx].name, sizeof ha_items[idx].name, "%.63s", p1);
  snprintf(ha_items[idx].state, sizeof ha_items[idx].state, "%.51s", p2);
  ha_items[idx].is_sensor = !strncmp(line, "sensor.", 7);
  ha_items[idx].is_camera = !strncmp(line, "camera.", 7);
  ha_items[idx].is_on = (!strcmp(p2, "on") || !strcmp(p2, "heat") ||
                         !strcmp(p2, "cool") || !strcmp(p2, "open") ||
                         !strcmp(p2, "recording") || !strcmp(p2, "streaming"));
  idx++;
 }
 if (idx > 0) ha_count = idx;
 fclose(f);
}

static int ha_item_matches_filter(const struct ha_entity *e) {
 if (ha_filter == 1) return e->is_camera;
 if (ha_filter == 2) return !e->is_camera && !e->is_sensor;
 if (ha_filter == 3) return e->is_sensor;
 return 1;
}

static int ha_collect_filtered(int *out_idx, int max_out) {
 int n = 0;
 for (int i = 0; i < ha_count && n < max_out; i++) {
  if (ha_item_matches_filter(&ha_items[i])) out_idx[n++] = i;
 }
 return n;
}

static int ha_first_camera_idx(void) {
 for (int i = 0; i < ha_count; i++) {
  if (ha_items[i].is_camera) return i;
 }
 return -1;
}

/* Vector icons for Cinema Smart Home header & rail cards */
static void ha_draw_home_logo(int x, int y) {
 uint16_t sky = rgb(56, 189, 248), white = rgb(246, 248, 252);
 bento_fill_rr(x, y, 34, 34, 9, sky, 255U);
 for (int r = 0; r < 9; r++) bento_fill_rr(x + 17 - r, y + 6 + r, r * 2 + 1, 1, 0, white, 255U);
 bento_fill_rr(x + 9, y + 15, 16, 12, 2, white, 255U);
 bento_fill_rr(x + 15, y + 20, 4, 7, 1, sky, 255U);
}

static void ha_draw_entity_icon(int cx, int cy, const struct ha_entity *e) {
 uint16_t white = rgb(246, 248, 252), dark = rgb(14, 16, 24);
 uint16_t amber = rgb(251, 191, 36), sky = rgb(56, 189, 248), crimson = rgb(229, 9, 20), mint = rgb(52, 211, 153);
 if (e->is_camera) {
  bento_fill_rr(cx - 14, cy - 10, 22, 20, 5, crimson, 255U);
  bento_fill_rr(cx + 8, cy - 5, 6, 10, 2, crimson, 255U);
  bento_dot(cx - 3, cy, 5, dark);
  bento_dot(cx - 3, cy, 2, white);
 } else if (e->is_sensor) {
  bento_fill_rr(cx - 12, cy + 4, 5, 8, 2, sky, 255U);
  bento_fill_rr(cx - 3, cy - 3, 5, 15, 2, mint, 255U);
  bento_fill_rr(cx + 6, cy - 10, 5, 22, 2, amber, 255U);
 } else if (!strncmp(e->id, "light.", 6)) {
  bento_dot(cx, cy - 2, 10, e->is_on ? amber : rgb(75, 85, 99));
  bento_dot(cx, cy - 2, 5, e->is_on ? white : rgb(107, 114, 128));
  bento_fill_rr(cx - 4, cy + 8, 8, 5, 2, rgb(156, 163, 175), 255U);
 } else {
  bento_dot(cx, cy, 11, e->is_on ? mint : rgb(75, 85, 99));
  bento_dot(cx, cy, 6, dark);
  bento_fill_rr(cx - 2, cy - 9, 4, 9, 1, e->is_on ? white : rgb(156, 163, 175), 255U);
 }
}

static void ha_draw_toggle_pill(int x, int y, int w, int h, int on) {
 uint16_t track = on ? rgb(16, 185, 129) : rgb(42, 46, 58);
 bento_fill_rr(x, y, w, h, h / 2, track, 255U);
 bento_stroke_rr(x, y, w, h, h / 2, on ? rgb(110, 231, 183) : rgb(255, 255, 255), on ? 130U : 40U);
 int kx = on ? (x + w - h / 2) : (x + h / 2);
 bento_dot(kx, y + h / 2, h / 2 - 4, rgb(255, 255, 255));
}

/* Draw decoded 1024x600 P6 PPM frame from /run/pd10/ha-cam.ppm fullscreen. */
static int ha_draw_cam_ppm(void) {
#ifdef PD10_GPU_DL_H
 if (gpu_dl_active()) {
  static ino_t cam_ino;
  static time_t cam_mt;
  static uint32_t cam_gen;
  static uint16_t cam_buf[W * H];
  struct stat st;
  if (stat("/run/pd10/ha-cam.ppm", &st) != 0) return 0;
  if (st.st_ino != cam_ino || st.st_mtime != cam_mt || !cam_gen) {
   FILE *f = fopen("/run/pd10/ha-cam.ppm", "rb");
   if (!f) return 0;
   char hdr[16];
   if (fread(hdr, 1, 15, f) != 15 || memcmp(hdr, "P6\n1024 600\n255", 15) != 0 || fgetc(f) != '\n') {
    fclose(f);
    return 0;
   }
   unsigned char row[W * 3];
   for (int y = 0; y < H; y++) {
    if (fread(row, 1, sizeof row, f) != sizeof row) { fclose(f); return 0; }
    uint16_t *dst = cam_buf + y * W;
    for (int x = 0; x < W; x++) dst[x] = rgb(row[x * 3], row[x * 3 + 1], row[x * 3 + 2]);
   }
   fclose(f);
   cam_ino = st.st_ino;
   cam_mt = st.st_mtime;
   cam_gen++;
   if (!cam_gen) cam_gen = 1U;
  }
  gpu_dl_publish_image(GPU_IMG_HA_CAM, W, H, cam_buf, cam_gen);
  gpu_dl_image_clip(GPU_IMG_HA_CAM, 0, 0, W, H, 0, 0xffffffffU, 0, 0, W, H);
  return 1;
 }
#endif
 FILE *f = fopen("/run/pd10/ha-cam.ppm", "rb");
 if (!f) return 0;
 char hdr[16];
 if (fread(hdr, 1, 15, f) != 15 || memcmp(hdr, "P6\n1024 600\n255", 15) != 0) {
  fclose(f);
  return 0;
 }
 if (fgetc(f) != '\n') { fclose(f); return 0; }
 unsigned char row[W * 3];
 for (int y = 0; y < H; y++) {
  if (fread(row, 1, sizeof row, f) != sizeof row) { fclose(f); return 0; }
  uint16_t *dst = pixels + y * W;
  for (int x = 0; x < W; x++) dst[x] = rgb(row[x * 3], row[x * 3 + 1], row[x * 3 + 2]);
 }
 fclose(f);
 return 1;
}

static void ha_cam_render(void) {
 uint16_t white = rgb(246, 248, 252), muted = rgb(156, 163, 175);
 uint16_t sky = rgb(56, 189, 248), coral = rgb(248, 113, 113), crimson = rgb(229, 9, 20);
 ha_poll_host_and_status();

 time_t now = time(NULL);
 if (now >= ha_cam_next_poll && ha_cam_id[0]) {
  ha_cam_next_poll = now + 4;
  ha_write_request("camera", ha_cam_id);
 }

 if (!ha_draw_cam_ppm()) {
  yt_cinema_bg();
  bento_fill_rr(160, 176, 704, 248, 20, rgb(16, 18, 28), 245U);
  bento_stroke_rr(160, 176, 704, 248, 20, crimson, 140U);
  text_wrap_clip(200, 232, ha_cam_name[0] ? ha_cam_name : ha_cam_id, 2, white, 30, 1, 190, 224, 840, 272);
  text_wrap_clip(200, 294, ha_status, 1, ha_status_err ? coral : sky, 62, 2, 190, 284, 840, 360);
 }

 /* Cinema Translucent Top HUD */
 bento_fill_rr(0, 0, W, 62, 0, rgb(8, 9, 14), 215U);
 bento_hline(0, 61, W, rgb(255, 255, 255), 24U);
 bento_fill_rr(16, 12, 134, 38, 19, rgb(26, 29, 42), 245U);
 bento_stroke_rr(16, 12, 134, 38, 19, rgb(255, 255, 255), 42U);
 text(43, 22, "← POWRÓT", 1, white);
 bento_fill_rr(160, 18, 84, 26, 13, crimson, 255U);
 text(172, 23, "● LIVE", 1, white);
 text_wrap_clip(256, 12, ha_cam_name[0] ? ha_cam_name : ha_cam_id, 2, white, 20, 1, 252, 8, 666, 42);
 text_wrap_clip(256, 42, ha_status, 1, ha_status_err ? coral : muted, 41, 1, 252, 38, 666, 60);
 bento_fill_rr(680, 12, 152, 38, 19, white, 255U);
 text(721, 22, "ODŚWIEŻ", 1, rgb(12, 14, 20));
 bento_fill_rr(844, 12, 162, 38, 19, rgb(26, 29, 42), 245U);
 bento_stroke_rr(844, 12, 162, 38, 19, rgb(255, 255, 255), 42U);
 text(885, 22, "PULPIT →", 1, white);
}

static void ha_ui_render(void) {
 if (ha_cam_active) { ha_cam_render(); return; }
 uint16_t white = rgb(246, 248, 252), muted = rgb(156, 163, 175), dark = rgb(12, 14, 20);
 uint16_t sky = rgb(56, 189, 248), mint = rgb(52, 211, 153);
 uint16_t crimson = rgb(229, 9, 20), amber = rgb(251, 191, 36), coral = rgb(248, 113, 113);
 ha_poll_states();
 yt_cinema_bg();

 /* Count categories for Hero summary badges */
 int n_cams = 0, n_on = 0, n_sens = 0;
 for (int i = 0; i < ha_count; i++) {
  if (ha_items[i].is_camera) n_cams++;
  else if (ha_items[i].is_sensor) n_sens++;
  else if (ha_items[i].is_on) n_on++;
 }

 /* Netflix Cinema Top Navigation Bar (aligned to 18..1006 grid, cy=29) */
#ifdef PD10_SGX_LIVE_METRICS
 sgx_mesa_rect(0, 0, W, 58, 0xeb08090eU);
 sgx_mesa_rect(722, 10, 134, 38, 0xffe50914U);
#endif
 bento_fill_rr(0, 0, W, 58, 0, rgb(8, 9, 14), 235U);
 bento_hline(0, 57, W, rgb(255, 255, 255), 24U);
 ha_draw_home_logo(18, 12);
 text(62, 16, "SMART HOME", 2, white);

 /* Live Host Status Pill (286..710, flush gap before ODŚWIEŻ) */
 bento_fill_rr(286, 10, 424, 38, 19, rgb(20, 23, 34), 245U);
 bento_stroke_rr(286, 10, 424, 38, 19, ha_status_err ? coral : mint, 110U);
 bento_dot(304, 29, 4, ha_status_err ? coral : mint);
 char host_lbl[128];
 snprintf(host_lbl, sizeof host_lbl, "%.28s:%.6s", ha_host, ha_port);
 text_wrap_clip(318, 21, host_lbl, 1, white, 36, 1, 314, 14, 702, 44);

 bento_fill_rr(722, 10, 134, 38, 19, crimson, 255U);
 text(754, 21, "ODŚWIEŻ", 1, white);
 bento_fill_rr(868, 10, 138, 38, 19, rgb(24, 27, 38), 245U);
 bento_stroke_rr(868, 10, 138, 38, 19, rgb(255, 255, 255), 40U);
 text(897, 21, "PULPIT →", 1, white);

 /* Category Filter Pills Strip (y=66..96, flush 18..1006) */
 static const char *const tabs[4] = {"WSZYSTKIE", "KAMERY", "ŚWIATŁA", "CZUJNIKI"};
 for (int i = 0; i < 4; i++) {
  int tx = 18 + i * 162;
  int act = (ha_filter == i);
  int lx = tx + (152 - text_cols(tabs[i]) * 10) / 2;
  if (lx < tx + 8) lx = tx + 8;
  bento_fill_rr(tx, 66, 152, 30, 15, act ? white : rgb(22, 25, 36), 255U);
  if (!act) bento_stroke_rr(tx, 66, 152, 30, 15, rgb(255, 255, 255), 36U);
  text_wrap_clip(lx, 73, tabs[i], 1, act ? dark : rgb(209, 213, 219), 14, 1, tx + 6, 68, tx + 146, 94);
 }
 {
  char sum_lbl[64];
  snprintf(sum_lbl, sizeof sum_lbl, "KAM: %d • WŁ: %d • CZUJ: %d", n_cams, n_on, n_sens);
  bento_fill_rr(672, 66, 334, 30, 15, rgb(18, 21, 32), 230U);
  bento_stroke_rr(672, 66, 334, 30, 15, rgb(255, 255, 255), 28U);
  int sx = 672 + (334 - text_cols(sum_lbl) * 10) / 2;
  if (sx < 684) sx = 684;
  text_clip(sx, 73, sum_lbl, 1, muted, 680, 68, 1000, 94);
 }

 /* Netflix Full-Bleed Live Camera / Smart Home Hero Billboard (x=18..1006, y=106..332, 988x226) */
 int hx = 18, hy = 106, hw = 988, hh = 226;
 int cam_idx = ha_first_camera_idx();
 bento_fill_rr_grad(hx, hy, hw, hh, 18, rgb(20, 26, 44), rgb(10, 12, 20), 255U);
 int drew_cam = 0;
 if (cam_idx >= 0) {
  drew_cam = yt_draw_ppm_box("/run/pd10/ha-cam.ppm", hx + 4, hy + 4, hw - 8, hh - 8, 1);
  if (!drew_cam && !ha_hero_cam_requested) {
   ha_hero_cam_requested = 1;
   ha_write_request("camera", ha_items[cam_idx].id);
  }
 }
 if (!drew_cam) {
  bento_dot(hx + hw - 210, hy + 112, 94, rgb(18, 36, 58));
  bento_dot(hx + hw - 210, hy + 112, 62, rgb(26, 54, 86));
  bento_dot(hx + hw - 210, hy + 112, 34, cam_idx >= 0 ? crimson : sky);
 }
 bento_stroke_rr(hx, hy, hw, hh, 18, cam_idx >= 0 ? crimson : sky, 120U);

 /* Hero Overlay Content */
 {
  const char *hbl = cam_idx >= 0 ? "● LIVE KAMERA" : "● SMART HOME";
  int hbw = text_cols(hbl) * 10 + 26;
  bento_fill_rr(hx + 26, hy + 18, hbw, 24, 12, cam_idx >= 0 ? crimson : sky, 255U);
  text(hx + 39, hy + 22, hbl, 1, cam_idx >= 0 ? white : dark);
 }
 const char *htitle = (cam_idx >= 0) ? ha_items[cam_idx].name : "Panel Home Assistant";
 text_wrap_clip(hx + 26, hy + 54, htitle, 2, white, 28, 1, hx + 24, hy + 48, hx + 580, hy + 92);
 text_wrap_clip(hx + 26, hy + 98, ha_status, 1, ha_status_err ? coral : rgb(209, 213, 219), 55, 2,
                hx + 24, hy + 94, hx + 580, hy + 144);

 /* Hero Primary Netflix CTAs (y = hy + 162 = 268, h = 44) */
 {
  const char *c1 = cam_idx >= 0 ? "▶ PEŁNY EKRAN" : "ODŚWIEŻ ENCJE";
  const char *c2 = cam_idx >= 0 ? "ODŚWIEŻ KLATKĘ" : "ZMIEŃ HOST";
  bento_fill_rr(hx + 26, hy + 162, 194, 44, 10, white, 255U);
  text(hx + 26 + (194 - text_cols(c1) * 10) / 2, hy + 175, c1, 1, dark);

  bento_fill_rr(hx + 232, hy + 162, 186, 44, 10, rgb(34, 38, 52), 225U);
  bento_stroke_rr(hx + 232, hy + 162, 186, 44, 10, rgb(255, 255, 255), 64U);
  text(hx + 232 + (186 - text_cols(c2) * 10) / 2, hy + 175, c2, 1, white);
 }

 /* Horizontal 4-Card Device & Camera Rail Header (y=344..376) */
 int fidx[HA_UI_MAX_ITEMS];
 int fcnt = ha_collect_filtered(fidx, HA_UI_MAX_ITEMS);
 if (ha_page * 4 >= fcnt) ha_page = 0;

 text(18, 351, "TWOJE URZĄDZENIA I KAMERY", 1, white);
 if (fcnt > 4) {
  int pages = (fcnt + 3) / 4;
  char plbl[32];
  snprintf(plbl, sizeof plbl, "STRONA %d/%d", ha_page + 1, pages);
  text(690, 352, plbl, 1, muted);
  bento_fill_rr(812, 344, 90, 28, 14, rgb(24, 27, 38), 245U);
  bento_stroke_rr(812, 344, 90, 28, 14, rgb(255, 255, 255), 44U);
  text(827, 350, "← POP.", 1, white);
  bento_fill_rr(912, 344, 94, 28, 14, rgb(24, 27, 38), 245U);
  bento_stroke_rr(912, 344, 94, 28, 14, rgb(255, 255, 255), 44U);
  text(924, 350, "NAST. →", 1, white);
 }

 if (fcnt == 0) {
  bento_fill_rr(18, 382, 988, 192, 16, rgb(18, 20, 30), 255U);
  bento_stroke_rr(18, 382, 988, 192, 16, rgb(255, 255, 255), 36U);
  text_wrap_clip(52, 464, "Brak encji w tej kategorii — kliknij ODŚWIEŻ lub ustaw token HA w panelu WWW.", 2,
                 muted, 46, 2, 48, 444, 964, 532);
 } else {
  int base = ha_page * 4;
  for (int i = 0; i < 4; i++) {
   int fi = base + i;
   if (fi >= fcnt) break;
   const struct ha_entity *e = &ha_items[fidx[fi]];
   int rx = 18 + i * 250, ry = 382, rw = 236, rh = 192;
   int active = e->is_on && !e->is_sensor && !e->is_camera;
   int is_light = !strncmp(e->id, "light.", 6);
   uint16_t acc = e->is_camera ? crimson : active ? (is_light ? amber : mint) : e->is_sensor ? sky : rgb(100, 116, 139);
   uint16_t card_top = e->is_camera ? rgb(34, 16, 24) : active ? (is_light ? rgb(46, 36, 18) : rgb(16, 44, 38)) : rgb(22, 25, 36);

   bento_fill_rr_grad(rx, ry, rw, rh, 14, card_top, rgb(14, 16, 24), 255U);
   bento_stroke_rr(rx, ry, rw, rh, 14, acc, (e->is_camera || active) ? 195U : 48U);
   bento_fill_rr(rx + 18, ry + 2, 56, 3, 1, acc, 255U);

   /* Icon badge + Domain Tag */
   bento_fill_rr(rx + 14, ry + 16, 42, 42, 12, rgb(12, 14, 22), 235U);
   bento_stroke_rr(rx + 14, ry + 16, 42, 42, 12, acc, 95U);
   ha_draw_entity_icon(rx + 35, ry + 37, e);
   text(rx + 66, ry + 28, e->is_camera ? "KAMERA" : e->is_sensor ? "CZUJNIK" : is_light ? "ŚWIATŁO" : "STEROWANIE", 1, acc);

   /* Friendly Name */
   text_wrap_clip(rx + 14, ry + 70, e->name, 2, white, 10, 2, rx + 12, ry + 66, rx + rw - 12, ry + 132);

   /* Bottom Control Area */
   if (e->is_camera) {
    bento_fill_rr(rx + 14, ry + 138, rw - 28, 38, 10, crimson, 255U);
    text(rx + 14 + (rw - 28 - 140) / 2, ry + 149, "● PODGLĄD LIVE", 1, white);
   } else if (e->is_sensor) {
    bento_fill_rr(rx + 14, ry + 136, rw - 28, 40, 10, rgb(10, 14, 24), 245U);
    bento_stroke_rr(rx + 14, ry + 136, rw - 28, 40, 10, sky, 90U);
    text_wrap_clip(rx + 22, ry + 147, e->state, 2, sky, 10, 1, rx + 18, ry + 140, rx + rw - 18, ry + 174);
   } else {
    text(rx + 16, ry + 150, active ? "WŁĄCZONE" : "WYŁĄCZONE", 1, active ? acc : muted);
    ha_draw_toggle_pill(rx + rw - 78, ry + 142, 64, 32, active);
   }
  }
 }
}

static void ha_ui_touch(int x, int y) {
 if (ha_cam_active) {
  if (hit(x, y, 16, 12, 134, 38)) { ha_cam_active = 0; return; }
  if (hit(x, y, 844, 12, 162, 38)) { ha_cam_active = 0; desktop_page = 0; return; }
  if (hit(x, y, 680, 12, 152, 38) || y >= 62) {
   ha_status_err = 0;
   ha_cam_next_poll = time(NULL) + 4;
   snprintf(ha_status, sizeof ha_status, "Pobieranie klatki z %.63s...", ha_cam_name[0] ? ha_cam_name : ha_cam_id);
   ha_write_request("camera", ha_cam_id);
  }
  return;
 }
 /* Top Bar */
 if (hit(x, y, 868, 10, 138, 38)) { desktop_page = 0; return; }
 if (hit(x, y, 722, 10, 134, 38)) {
  ha_status_err = 0;
  snprintf(ha_status, sizeof ha_status, "Łączenie z %.80s:%.8s...", ha_host, ha_port);
  ha_write_request("refresh", "");
  return;
 }
 if (hit(x, y, 286, 10, 424, 38)) {
  ha_host_override = 1;
  if (!strcmp(ha_host, "pliki")) snprintf(ha_host, sizeof ha_host, "pliki.local");
  else snprintf(ha_host, sizeof ha_host, "pliki");
  ha_status_err = 0;
  snprintf(ha_status, sizeof ha_status, "Zmieniono host na %.80s:%.8s (kliknij ODŚWIEŻ)", ha_host, ha_port);
  return;
 }

 /* Category Filter Tabs (y=66..96) */
 for (int i = 0; i < 4; i++) {
  if (hit(x, y, 18 + i * 162, 66, 152, 30)) {
   ha_filter = i;
   ha_page = 0;
   return;
  }
 }

 /* Hero Billboard CTAs (hx=18, hy=106 -> y=268, h=44) */
 int cam_idx = ha_first_camera_idx();
 if (hit(x, y, 44, 268, 194, 44)) {
  if (cam_idx >= 0) {
   snprintf(ha_cam_id, sizeof ha_cam_id, "%.63s", ha_items[cam_idx].id);
   snprintf(ha_cam_name, sizeof ha_cam_name, "%.63s", ha_items[cam_idx].name);
   ha_status_err = 0;
   snprintf(ha_status, sizeof ha_status, "Strumień kamery %.63s...", ha_cam_name);
   ha_write_request("camera-stream", ha_cam_id);
   media_player_open_now("ha", "mjpeg", ha_cam_name);
  } else {
   ha_status_err = 0;
   ha_write_request("refresh", "");
  }
  return;
 }
 if (hit(x, y, 250, 268, 186, 44)) {
  if (cam_idx >= 0) {
   ha_status_err = 0;
   snprintf(ha_status, sizeof ha_status, "Odświeżanie klatki z %.63s...", ha_items[cam_idx].name);
   ha_write_request("camera", ha_items[cam_idx].id);
  } else {
   ha_host_override = 1;
   if (!strcmp(ha_host, "pliki")) snprintf(ha_host, sizeof ha_host, "pliki.local");
   else snprintf(ha_host, sizeof ha_host, "pliki");
  }
  return;
 }

 int fidx[HA_UI_MAX_ITEMS];
 int fcnt = ha_collect_filtered(fidx, HA_UI_MAX_ITEMS);
 int pages = (fcnt + 3) / 4;
 if (fcnt > 4 && hit(x, y, 812, 344, 90, 28)) {
  if (ha_page > 0) ha_page--;
  return;
 }
 if (fcnt > 4 && hit(x, y, 912, 344, 94, 28)) {
  if (ha_page + 1 < pages) ha_page++;
  return;
 }

 /* Horizontal 4-Card Rail (y=382..574) */
 int base = ha_page * 4;
 for (int i = 0; i < 4; i++) {
  int fi = base + i;
  if (fi >= fcnt) break;
  int idx = fidx[fi];
  if (hit(x, y, 18 + i * 250, 382, 236, 192)) {
   if (ha_items[idx].is_camera) {
    snprintf(ha_cam_id, sizeof ha_cam_id, "%.63s", ha_items[idx].id);
    snprintf(ha_cam_name, sizeof ha_cam_name, "%.63s", ha_items[idx].name);
    ha_status_err = 0;
    snprintf(ha_status, sizeof ha_status, "Strumień kamery %.63s...", ha_cam_name);
    ha_write_request("camera-stream", ha_cam_id);
    media_player_open_now("ha", "mjpeg", ha_cam_name);
    return;
   }
   if (ha_items[idx].is_sensor) {
    ha_status_err = 0;
    snprintf(ha_status, sizeof ha_status, "Odświeżanie czujnika %.63s...", ha_items[idx].name);
    ha_write_request("refresh", "");
    return;
   }
   ha_items[idx].is_on = !ha_items[idx].is_on;
   snprintf(ha_items[idx].state, sizeof ha_items[idx].state, "%s", ha_items[idx].is_on ? "on" : "off");
   ha_write_request("toggle", ha_items[idx].id);
   ha_status_err = 0;
   snprintf(ha_status, sizeof ha_status, "Wysyłanie komendy: %.63s -> %.31s", ha_items[idx].name, ha_items[idx].state);
   return;
  }
 }
}

#endif
