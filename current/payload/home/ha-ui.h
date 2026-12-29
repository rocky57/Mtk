#ifndef PD10_HA_UI_H
#define PD10_HA_UI_H

/* Fullscreen Home Assistant API desktop (desktop_page == -1). */

struct ha_entity {
 char id[64];
 char name[64];
 char state[32];
 int is_on;
};

static char ha_host[96] = "pliki";
static char ha_port[12] = "8123";
static char ha_status[160] = "Host: pliki:8123 (kliknij ODŚWIEŻ, aby pobrać encje)";
static struct ha_entity ha_items[6];
static int ha_count;

static void ha_seed_defaults(void) {
 if (ha_count > 0) return;
 struct ha_entity def[4] = {
  {"light.salon", "Światło Salon", "off", 0},
  {"light.sypialnia", "Światło Sypialnia", "off", 0},
  {"switch.biurko", "Biurko", "off", 0},
  {"sensor.temperatura", "Temperatura", "21.5 C", 1}
 };
 memcpy(ha_items, def, sizeof def);
 ha_count = 4;
}

static void ha_write_request(const char *cmd, const char *entity_id) {
 FILE *f = fopen("/run/pd10/ha-request.txt", "wb");
 if (!f) {
  snprintf(ha_status, sizeof ha_status, "Błąd zapisu /run/pd10/ha-request.txt");
  return;
 }
 fprintf(f, "%s\n%s\n%s\n%s\n", cmd, ha_host, ha_port, entity_id ? entity_id : "");
 fclose(f);
}

static void ha_poll_states(void) {
 FILE *f = fopen("/run/pd10/ha-states.txt", "rb");
 if (!f) return;
 char line[256];
 int idx = 0;
 while (idx < 6 && fgets(line, sizeof line, f)) {
  size_t n = strlen(line);
  while (n && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = 0;
  char *p1 = strchr(line, '|');
  char *p2 = p1 ? strchr(p1 + 1, '|') : NULL;
  if (!p1 || !p2) continue;
  *p1++ = 0;
  *p2++ = 0;
  snprintf(ha_items[idx].id, sizeof ha_items[idx].id, "%.63s", line);
  snprintf(ha_items[idx].name, sizeof ha_items[idx].name, "%.63s", p1);
  snprintf(ha_items[idx].state, sizeof ha_items[idx].state, "%.31s", p2);
  ha_items[idx].is_on = !strcmp(p2, "on");
  idx++;
 }
 if (idx > 0) {
  ha_count = idx;
  snprintf(ha_status, sizeof ha_status, "Połączono z %s:%s (%d encji)", ha_host, ha_port, ha_count);
 }
 fclose(f);
}

static void ha_ui_render(void) {
 uint16_t white = rgb(241, 245, 249), muted = rgb(148, 163, 184), sky = rgb(56, 189, 248), mint = rgb(52, 211, 153);
 ha_seed_defaults();
 ha_poll_states();
 bento_sub_bg();

 /* Header */
 text(24, 22, "Home Assistant", 2, white);
 char host_lbl[128];
 snprintf(host_lbl, sizeof host_lbl, "SERWER: %s:%s", ha_host, ha_port);
 bento_pill(310, 18, 250, 40, host_lbl, 0, 3);
 bento_pill(576, 16, 150, 44, "ODŚWIEŻ", 1, 2);
 bento_pill(850, 16, 150, 44, "PULPIT →", 0, 0);

 text_wrap_clip(24, 72, ha_status, 1, sky, 96, 1, 24, 68, 996, 98);

 /* 2x3 Bento entity grid */
 for (int i = 0; i < ha_count && i < 6; i++) {
  int col = i % 3, row = i / 3;
  int x = 24 + col * 332, y = 112 + row * 196, w = 312, h = 176;
  const struct ha_entity *e = &ha_items[i];
  bento_glass_elevated(x, y, w, h, 20,
                       e->is_on ? rgb(18, 68, 64) : rgb(22, 34, 54),
                       e->is_on ? rgb(12, 46, 44) : rgb(14, 22, 38),
                       225U, e->is_on ? mint : rgb(148, 163, 184), e->is_on ? 160U : 64U,
                       rgb(255, 255, 255), 40U);
  bento_dot(x + 28, y + 32, 10, e->is_on ? mint : muted);
  text_wrap_clip(x + 48, y + 20, e->name, 2, white, 14, 1, x + 46, y + 14, x + w - 16, y + 54);
  text_wrap_clip(x + 20, y + 72, e->id, 1, muted, 28, 1, x + 18, y + 66, x + w - 16, y + 96);
  bento_pill(x + 20, y + 112, w - 40, 44, e->state, e->is_on, e->is_on ? 2 : 0);
 }

 text(24, 564, "Pulpit -1: Home Assistant API (domyślny host: pliki) • Przesuń w lewo -> Pulpit", 1, muted);
}

static void ha_ui_touch(int x, int y) {
 if (hit(x, y, 850, 16, 150, 44)) { desktop_page = 0; return; }
 if (hit(x, y, 576, 16, 150, 44)) {
  snprintf(ha_status, sizeof ha_status, "Odświeżanie %s:%s...", ha_host, ha_port);
  ha_write_request("refresh", "");
  return;
 }
 if (hit(x, y, 310, 18, 250, 40)) {
  /* Toggle between pliki and pliki.local */
  if (!strcmp(ha_host, "pliki")) snprintf(ha_host, sizeof ha_host, "pliki.local");
  else snprintf(ha_host, sizeof ha_host, "pliki");
  snprintf(ha_status, sizeof ha_status, "Zmieniono host na %s:%s", ha_host, ha_port);
  return;
 }
 for (int i = 0; i < ha_count && i < 6; i++) {
  int col = i % 3, row = i / 3;
  int ex = 24 + col * 332, ey = 112 + row * 196, ew = 312, eh = 176;
  if (hit(x, y, ex, ey, ew, eh)) {
   ha_items[i].is_on = !ha_items[i].is_on;
   snprintf(ha_items[i].state, sizeof ha_items[i].state, "%s", ha_items[i].is_on ? "on" : "off");
   ha_write_request("toggle", ha_items[i].id);
   snprintf(ha_status, sizeof ha_status, "Wysłano toggle: %s -> %s", ha_items[i].id, ha_items[i].state);
   return;
  }
 }
}

#endif
