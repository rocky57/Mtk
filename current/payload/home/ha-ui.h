#ifndef PD10_HA_UI_H
#define PD10_HA_UI_H

/* Fullscreen Home Assistant REST API desktop (desktop_page == -1) with camera.* viewer. */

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
static char ha_status[192] = "Host: pliki:8123 — kliknij ODŚWIEŻ (token HA ustaw w panelu WWW lub SD)";
static int ha_status_err;
static int ha_host_override;
static struct ha_entity ha_items[HA_UI_MAX_ITEMS];
static int ha_count;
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
  {"sensor.temperatura", "Temperatura", "—", 0, 1, 0}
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
 if (idx > 0) {
  ha_count = idx;
  if (ha_page * 6 >= ha_count) ha_page = 0;
 }
 fclose(f);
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
  bento_glass_elevated(160, 180, 704, 240, 22, rgb(22, 34, 56), rgb(12, 20, 36), 230U,
                       rgb(167, 139, 250), 120U, rgb(255, 255, 255), 40U);
  text_wrap_clip(200, 240, ha_cam_name[0] ? ha_cam_name : ha_cam_id, 2, white, 30, 1, 190, 230, 840, 280);
  text_wrap_clip(200, 300, ha_status, 1, ha_status_err ? coral : sky, 62, 2, 190, 290, 840, 360);
 }

 /* Translucent HUD overlay at top */
 bento_fill_rr(0, 0, W, 68, 0, rgb(8, 14, 26), 190U);
 music_pill_btn(16, 12, 150, 44, "← POWRÓT", 0, 0);
 text_wrap_clip(184, 14, ha_cam_name[0] ? ha_cam_name : ha_cam_id, 2, white, 26, 1, 180, 8, 650, 44);
 text_wrap_clip(184, 46, ha_status, 1, ha_status_err ? coral : muted, 48, 1, 180, 42, 650, 66);
 music_pill_btn(676, 12, 168, 44, "ODŚWIEŻ", 1, 2);
 music_pill_btn(858, 12, 150, 44, "PULPIT →", 0, 0);
}

static void ha_ui_render(void) {
 if (ha_cam_active) { ha_cam_render(); return; }
 uint16_t white = rgb(241, 245, 249), muted = rgb(148, 163, 184);
 uint16_t sky = rgb(56, 189, 248), mint = rgb(52, 211, 153);
 uint16_t violet = rgb(167, 139, 250), coral = rgb(248, 113, 113);
 ha_seed_defaults();
 ha_poll_states();
 bento_sub_bg();

 /* Header */
 text(24, 22, "Home Assistant", 2, white);
 char host_lbl[128];
 snprintf(host_lbl, sizeof host_lbl, "SERWER: %.80s:%.8s", ha_host, ha_port);
 music_pill_btn(304, 18, 280, 40, host_lbl, 0, 3);
 music_pill_btn(600, 16, 150, 44, "ODŚWIEŻ", 1, 2);
 music_pill_btn(850, 16, 150, 44, "PULPIT →", 0, 0);

 text_wrap_clip(24, 72, ha_status, 1, ha_status_err ? coral : sky, 96, 1, 24, 68, 996, 98);

 /* 2x3 Bento entity grid (supports up to 12 entities across 2 pages; cameras first) */
 int base = ha_page * 6;
 for (int i = 0; i < 6; i++) {
  int idx = base + i;
  if (idx >= ha_count) break;
  int col = i % 3, row = i / 3;
  int x = 24 + col * 332, y = 108 + row * 192, w = 312, h = 172;
  const struct ha_entity *e = &ha_items[idx];
  int active = e->is_on && !e->is_sensor && !e->is_camera;
  uint16_t top_c = e->is_camera ? rgb(38, 24, 66) : active ? rgb(18, 68, 64) : e->is_sensor ? rgb(20, 38, 64) : rgb(22, 34, 54);
  uint16_t bot_c = e->is_camera ? rgb(22, 14, 42) : active ? rgb(12, 46, 44) : rgb(14, 22, 38);
  uint16_t brd_c = e->is_camera ? violet : active ? mint : e->is_sensor ? sky : rgb(148, 163, 184);
  bento_glass_elevated(x, y, w, h, 20, top_c, bot_c, 225U, brd_c,
                       (e->is_camera || active) ? 160U : 68U, rgb(255, 255, 255), 40U);
  bento_dot(x + 28, y + 32, 10, e->is_camera ? violet : active ? mint : e->is_sensor ? sky : muted);
  text_wrap_clip(x + 48, y + 20, e->name, 2, white, 14, 1, x + 46, y + 14, x + w - 16, y + 54);
  text_wrap_clip(x + 20, y + 70, e->id, 1, muted, 28, 1, x + 18, y + 64, x + w - 16, y + 92);
  music_pill_btn(x + 20, y + 108, w - 40, 44, e->is_camera ? "PODGLĄD KAMERY" : e->state,
                 e->is_camera || active, e->is_camera ? 3 : active ? 2 : (e->is_sensor ? 3 : 0));
 }

 if (ha_count > 6) {
  music_pill_btn(24, 504, 170, 42, "← STRONA 1", ha_page == 0, 0);
  music_pill_btn(206, 504, 170, 42, "STRONA 2 →", ha_page == 1, 0);
  text(394, 516, "Konfiguracja hosta/IP i tokenu HA w panelu WWW lub na karcie SD.", 1, muted);
 } else {
  text(24, 560, "Pulpit -1: Home Assistant REST API (kamery + encje; host/token: WWW lub SD pd10-ha-token)", 1, muted);
 }
}

static void ha_ui_touch(int x, int y) {
 if (ha_cam_active) {
  if (hit(x, y, 16, 12, 150, 44)) { ha_cam_active = 0; return; }
  if (hit(x, y, 858, 12, 150, 44)) { ha_cam_active = 0; desktop_page = 0; return; }
  if (hit(x, y, 676, 12, 168, 44) || y >= 68) {
   ha_status_err = 0;
   ha_cam_next_poll = time(NULL) + 4;
   snprintf(ha_status, sizeof ha_status, "Pobieranie klatki z %.63s...", ha_cam_name[0] ? ha_cam_name : ha_cam_id);
   ha_write_request("camera", ha_cam_id);
  }
  return;
 }
 if (hit(x, y, 850, 16, 150, 44)) { desktop_page = 0; return; }
 if (hit(x, y, 600, 16, 150, 44)) {
  ha_status_err = 0;
  snprintf(ha_status, sizeof ha_status, "Łączenie z %.80s:%.8s...", ha_host, ha_port);
  ha_write_request("refresh", "");
  return;
 }
 if (hit(x, y, 304, 18, 280, 40)) {
  ha_host_override = 1;
  if (!strcmp(ha_host, "pliki")) snprintf(ha_host, sizeof ha_host, "pliki.local");
  else snprintf(ha_host, sizeof ha_host, "pliki");
  ha_status_err = 0;
  snprintf(ha_status, sizeof ha_status, "Zmieniono host na %.80s:%.8s (kliknij ODŚWIEŻ)", ha_host, ha_port);
  return;
 }
 if (ha_count > 6 && hit(x, y, 24, 504, 170, 42)) { ha_page = 0; return; }
 if (ha_count > 6 && hit(x, y, 206, 504, 170, 42)) { ha_page = 1; return; }
 int base = ha_page * 6;
 for (int i = 0; i < 6; i++) {
  int idx = base + i;
  if (idx >= ha_count) break;
  int col = i % 3, row = i / 3;
  int ex = 24 + col * 332, ey = 108 + row * 192, ew = 312, eh = 172;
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
