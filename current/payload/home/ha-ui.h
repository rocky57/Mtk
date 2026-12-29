#ifndef PD10_HA_UI_H
#define PD10_HA_UI_H

/* Fullscreen Home Assistant Smart Home Dashboard (desktop_page == -1) with camera.* viewer. */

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

static void ha_seed_defaults(void) {
 if (ha_count > 0) return;
 struct ha_entity def[4] = {
  {"camera.podjazd", "Kamera Podjazd", "idle", 0, 0, 1},
  {"light.salon", "Światło Salon", "off", 0, 0, 0},
  {"switch.biurko", "Biurko", "off", 0, 0, 0},
  {"sensor.temperatura", "Temperatura", "21.5 °C", 0, 1, 0}
 };
 memcpy(ha_items, def, sizeof def);
 ha_count = 4;
}

static void ha_write_request(const char *cmd, const char *entity_id) {
 FILE *f = fopen("/run/pd10/ha-request.txt", "wb");
 if (!f) {
  snprintf(ha_status, sizeof ha_status, "Błąd zapisu /run/pd10/ha-request.txt");
  ha_status_err = 1;
  return;
 }
 fprintf(f, "%s\n%s\n%s\n%s\n", cmd, ha_host, ha_port, entity_id ? entity_id : "");
 fclose(f);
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

/* Vector icons for Home Assistant header & entity tiles */
static void ha_draw_home_logo(int x, int y) {
 uint16_t sky = rgb(56, 189, 248), white = rgb(241, 245, 249);
 bento_fill_rr(x, y, 36, 36, 10, sky, 255U);
 for (int r = 0; r < 10; r++) bento_fill_rr(x + 18 - r, y + 6 + r, r * 2 + 1, 1, 0, white, 255U);
 bento_fill_rr(x + 10, y + 16, 16, 13, 2, white, 255U);
 bento_fill_rr(x + 16, y + 21, 5, 8, 1, sky, 255U);
}

static void ha_draw_entity_icon(int cx, int cy, const struct ha_entity *e) {
 uint16_t white = rgb(241, 245, 249), dark = rgb(14, 22, 38);
 uint16_t amber = rgb(251, 191, 36), sky = rgb(56, 189, 248), violet = rgb(167, 139, 250), mint = rgb(52, 211, 153);
 if (e->is_camera) {
  bento_fill_rr(cx - 16, cy - 11, 26, 22, 5, violet, 255U);
  bento_fill_rr(cx + 10, cy - 6, 7, 12, 2, violet, 255U);
  bento_dot(cx - 3, cy, 6, dark);
  bento_dot(cx - 3, cy, 3, sky);
  bento_dot(cx + 6, cy - 7, 2, rgb(244, 63, 94));
 } else if (e->is_sensor) {
  bento_fill_rr(cx - 14, cy + 4, 6, 10, 2, sky, 255U);
  bento_fill_rr(cx - 4, cy - 4, 6, 18, 2, mint, 255U);
  bento_fill_rr(cx + 6, cy - 12, 6, 26, 2, amber, 255U);
 } else if (!strncmp(e->id, "light.", 6)) {
  bento_dot(cx, cy - 3, 11, e->is_on ? amber : rgb(71, 85, 105));
  bento_dot(cx, cy - 3, 6, e->is_on ? white : rgb(100, 116, 139));
  bento_fill_rr(cx - 5, cy + 8, 10, 6, 2, rgb(148, 163, 184), 255U);
 } else {
  bento_dot(cx, cy, 12, e->is_on ? mint : rgb(71, 85, 105));
  bento_dot(cx, cy, 7, dark);
  bento_fill_rr(cx - 2, cy - 10, 4, 10, 1, e->is_on ? white : rgb(148, 163, 184), 255U);
 }
}

static void ha_draw_toggle_pill(int x, int y, int w, int h, int on) {
 uint16_t track = on ? rgb(16, 185, 129) : rgb(51, 65, 85);
 bento_fill_rr(x, y, w, h, h / 2, track, 255U);
 bento_stroke_rr(x, y, w, h, h / 2, on ? rgb(110, 231, 183) : rgb(100, 116, 139), 120U);
 int kx = on ? (x + w - h / 2) : (x + h / 2);
 bento_dot(kx, y + h / 2, h / 2 - 4, rgb(255, 255, 255));
}

/* Draw decoded 1024x600 P6 PPM frame from /run/pd10/ha-cam.ppm directly to pixels[]. */
static int ha_draw_cam_ppm(void) {
 FILE *f = fopen("/run/pd10/ha-cam.ppm", "rb");
 if (!f) return 0;
 char hdr[16];
 if (fread(hdr, 1, 15, f) != 15 || memcmp(hdr, "P6\n1024 600\n255", 15) != 0) {
  fclose(f);
  return 0;
 }
 int nl = fgetc(f);
 if (nl != '\n') { fclose(f); return 0; }
 unsigned char row[W * 3];
 for (int y = 0; y < H; y++) {
  if (fread(row, 1, sizeof row, f) != sizeof row) { fclose(f); return 0; }
  uint16_t *dst = pixels + y * W;
  for (int x = 0; x < W; x++) {
   dst[x] = rgb(row[x * 3], row[x * 3 + 1], row[x * 3 + 2]);
  }
 }
 fclose(f);
 return 1;
}

static void ha_cam_render(void) {
 uint16_t white = rgb(241, 245, 249), muted = rgb(148, 163, 184);
 uint16_t sky = rgb(56, 189, 248), coral = rgb(248, 113, 113);
 ha_poll_host_and_status();

 time_t now = time(NULL);
 if (now >= ha_cam_next_poll && ha_cam_id[0]) {
  ha_cam_next_poll = now + 4;
  ha_write_request("camera", ha_cam_id);
 }

 if (!ha_draw_cam_ppm()) {
  bento_sub_bg();
  bento_glass_elevated(160, 176, 704, 248, 24, rgb(22, 34, 56), rgb(12, 20, 36), 235U,
                       rgb(167, 139, 250), 140U, rgb(255, 255, 255), 40U);
  text_wrap_clip(200, 236, ha_cam_name[0] ? ha_cam_name : ha_cam_id, 2, white, 30, 1, 190, 226, 840, 276);
  text_wrap_clip(200, 296, ha_status, 1, ha_status_err ? coral : sky, 62, 2, 190, 286, 840, 360);
 }

 /* Sleek translucent top HUD */
 bento_fill_rr(0, 0, W, 68, 0, rgb(8, 14, 26), 205U);
 music_pill_btn(16, 12, 146, 44, "← POWRÓT", 0, 0);
 bento_dot(184, 28, 6, rgb(244, 63, 94));
 text_wrap_clip(200, 14, ha_cam_name[0] ? ha_cam_name : ha_cam_id, 2, white, 24, 1, 196, 8, 650, 44);
 text_wrap_clip(200, 46, ha_status, 1, ha_status_err ? coral : muted, 46, 1, 196, 42, 650, 66);
 music_pill_btn(676, 12, 168, 44, "ODŚWIEŻ", 1, 2);
 music_pill_btn(858, 12, 150, 44, "PULPIT →", 0, 0);
}

static void ha_ui_render(void) {
 if (ha_cam_active) { ha_cam_render(); return; }
 uint16_t white = rgb(241, 245, 249), muted = rgb(148, 163, 184);
 uint16_t sky = rgb(56, 189, 248), mint = rgb(52, 211, 153);
 uint16_t violet = rgb(167, 139, 250), amber = rgb(251, 191, 36), coral = rgb(248, 113, 113);
 ha_seed_defaults();
 ha_poll_states();
 bento_sub_bg();

 /* Modern Smart Home Header */
 ha_draw_home_logo(24, 16);
 text(72, 20, "Home Assistant", 2, white);

 /* Server Status Pill */
 bento_glass(344, 16, 266, 40, 20, rgb(18, 30, 50), 220U, ha_status_err ? coral : sky, 110U);
 bento_dot(364, 36, 5, ha_status_err ? coral : mint);
 char host_lbl[128];
 snprintf(host_lbl, sizeof host_lbl, "%.22s:%.6s", ha_host, ha_port);
 text_wrap_clip(378, 28, host_lbl, 1, white, 22, 1, 374, 20, 602, 52);

 music_pill_btn(624, 14, 154, 44, "ODŚWIEŻ", 1, 2);
 music_pill_btn(850, 14, 150, 44, "PULPIT →", 0, 0);

 /* Category Filter Segmented Bar */
 bento_glass(24, 70, 976, 46, 23, rgb(15, 23, 42), 195U, rgb(148, 163, 184), 60U);
 music_pill_btn(30, 74, 236, 38, "WSZYSTKIE", ha_filter == 0, 0);
 music_pill_btn(272, 74, 236, 38, "KAMERY", ha_filter == 1, 3);
 music_pill_btn(514, 74, 240, 38, "ŚWIATŁA / STER.", ha_filter == 2, 2);
 music_pill_btn(760, 74, 234, 38, "CZUJNIKI", ha_filter == 3, 0);

 text_wrap_clip(24, 124, ha_status, 1, ha_status_err ? coral : sky, 96, 1, 24, 120, 996, 146);

 int fidx[HA_UI_MAX_ITEMS];
 int fcnt = ha_collect_filtered(fidx, HA_UI_MAX_ITEMS);
 if (ha_page * 6 >= fcnt) ha_page = 0;

 if (fcnt == 0) {
  bento_glass_elevated(24, 154, 976, 320, 22, rgb(20, 32, 52), rgb(12, 20, 36), 230U,
                       rgb(148, 163, 184), 68U, rgb(255, 255, 255), 36U);
  text_wrap_clip(64, 286, "Brak encji w tej kategorii. Kliknij ODŚWIEŻ lub sprawdź konfigurację w panelu WWW.", 2, muted, 44, 2, 60, 270, 960, 370);
 } else {
  int base = ha_page * 6;
  for (int i = 0; i < 6; i++) {
   int fi = base + i;
   if (fi >= fcnt) break;
   const struct ha_entity *e = &ha_items[fidx[fi]];
   int col = i % 3, row = i / 3;
   int x = 24 + col * 332, y = 152 + row * 176, w = 312, h = 160;
   int active = e->is_on && !e->is_sensor && !e->is_camera;
   int is_light = !strncmp(e->id, "light.", 6);
   uint16_t top_c = e->is_camera ? rgb(38, 22, 68) : active ? (is_light ? rgb(66, 52, 22) : rgb(16, 66, 60)) : e->is_sensor ? rgb(18, 36, 62) : rgb(22, 34, 54);
   uint16_t bot_c = e->is_camera ? rgb(20, 12, 38) : active ? (is_light ? rgb(38, 30, 14) : rgb(10, 40, 38)) : rgb(12, 20, 36);
   uint16_t brd_c = e->is_camera ? violet : active ? (is_light ? amber : mint) : e->is_sensor ? sky : rgb(148, 163, 184);
   bento_glass_elevated(x, y, w, h, 20, top_c, bot_c, 232U, brd_c,
                        (e->is_camera || active) ? 165U : 66U, rgb(255, 255, 255), 40U);

   /* Top accent strip */
   bento_fill_rr(x + 24, y + 2, 56, 3, 1, brd_c, 230U);
   /* Vector Icon Badge */
   bento_glass(x + 18, y + 18, 46, 46, 14, rgb(12, 20, 36), 210U, brd_c, 96U);
   ha_draw_entity_icon(x + 41, y + 41, e);

   /* Friendly Name & Entity ID */
   text_wrap_clip(x + 74, y + 20, e->name, 2, white, 12, 1, x + 72, y + 14, x + w - 14, y + 50);
   text_wrap_clip(x + 74, y + 52, e->id, 1, muted, 22, 1, x + 72, y + 48, x + w - 14, y + 72);

   /* Bottom interactive control area */
   if (e->is_camera) {
    music_pill_btn(x + 18, y + 102, w - 36, 42, "OTWÓRZ PODGLĄD", 1, 3);
   } else if (e->is_sensor) {
    bento_glass(x + 18, y + 98, w - 36, 46, 14, rgb(10, 18, 34), 220U, sky, 85U);
    text_wrap_clip(x + 32, y + 110, e->state, 2, sky, 14, 1, x + 28, y + 102, x + w - 26, y + 140);
   } else {
    text(x + 22, y + 114, active ? "WŁĄCZONE" : "WYŁĄCZONE", 1, active ? (is_light ? amber : mint) : muted);
    ha_draw_toggle_pill(x + w - 84, y + 106, 66, 34, active);
   }
  }
 }

 if (fcnt > 6) {
  music_pill_btn(24, 512, 164, 40, "← STRONA 1", ha_page == 0, 0);
  music_pill_btn(200, 512, 164, 40, "STRONA 2 →", ha_page == 1, 0);
  text(384, 524, "Konfiguracja hosta/IP i tokenu HA w panelu WWW lub SD.", 1, muted);
 } else {
  text(24, 566, "Pulpit -1: Home Assistant Smart Home • Dotknij kamery lub kafelka • Przesuń w lewo -> Pulpit", 1, muted);
 }
}

static void ha_ui_touch(int x, int y) {
 if (ha_cam_active) {
  if (hit(x, y, 16, 12, 146, 44)) { ha_cam_active = 0; return; }
  if (hit(x, y, 858, 12, 150, 44)) { ha_cam_active = 0; desktop_page = 0; return; }
  if (hit(x, y, 676, 12, 168, 44) || y >= 68) {
   ha_status_err = 0;
   ha_cam_next_poll = time(NULL) + 4;
   snprintf(ha_status, sizeof ha_status, "Pobieranie klatki z %.63s...", ha_cam_name[0] ? ha_cam_name : ha_cam_id);
   ha_write_request("camera", ha_cam_id);
  }
  return;
 }
 if (hit(x, y, 850, 14, 150, 44)) { desktop_page = 0; return; }
 if (hit(x, y, 624, 14, 154, 44)) {
  ha_status_err = 0;
  snprintf(ha_status, sizeof ha_status, "Łączenie z %.80s:%.8s...", ha_host, ha_port);
  ha_write_request("refresh", "");
  return;
 }
 if (hit(x, y, 344, 16, 266, 40)) {
  ha_host_override = 1;
  if (!strcmp(ha_host, "pliki")) snprintf(ha_host, sizeof ha_host, "pliki.local");
  else snprintf(ha_host, sizeof ha_host, "pliki");
  ha_status_err = 0;
  snprintf(ha_status, sizeof ha_status, "Zmieniono host na %.80s:%.8s (kliknij ODŚWIEŻ)", ha_host, ha_port);
  return;
 }
 /* Category filter tabs */
 if (hit(x, y, 30, 74, 236, 38)) { ha_filter = 0; ha_page = 0; return; }
 if (hit(x, y, 272, 74, 236, 38)) { ha_filter = 1; ha_page = 0; return; }
 if (hit(x, y, 514, 74, 240, 38)) { ha_filter = 2; ha_page = 0; return; }
 if (hit(x, y, 760, 74, 234, 38)) { ha_filter = 3; ha_page = 0; return; }

 int fidx[HA_UI_MAX_ITEMS];
 int fcnt = ha_collect_filtered(fidx, HA_UI_MAX_ITEMS);
 if (fcnt > 6 && hit(x, y, 24, 512, 164, 40)) { ha_page = 0; return; }
 if (fcnt > 6 && hit(x, y, 200, 512, 164, 40)) { ha_page = 1; return; }

 int base = ha_page * 6;
 for (int i = 0; i < 6; i++) {
  int fi = base + i;
  if (fi >= fcnt) break;
  int idx = fidx[fi];
  int col = i % 3, row = i / 3;
  int ex = 24 + col * 332, ey = 152 + row * 176, ew = 312, eh = 160;
  if (hit(x, y, ex, ey, ew, eh)) {
   if (ha_items[idx].is_camera) {
    ha_cam_active = 1;
    snprintf(ha_cam_id, sizeof ha_cam_id, "%.63s", ha_items[idx].id);
    snprintf(ha_cam_name, sizeof ha_cam_name, "%.63s", ha_items[idx].name);
    ha_cam_next_poll = time(NULL) + 4;
    ha_status_err = 0;
    snprintf(ha_status, sizeof ha_status, "Pobieranie klatki z %.63s...", ha_cam_name);
    ha_write_request("camera", ha_cam_id);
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
