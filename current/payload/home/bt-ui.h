/* SPDX-License-Identifier: GPL-2.0-only */
/* Bluetooth (MT6620 / hci0) Settings UI and non-blocking HCI inquiry scanner. */
#ifndef NANO_BT_UI_H
#define NANO_BT_UI_H

#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/wait.h>

#define BT_MAX_DEVS 12
#define BT_AF_BLUETOOTH 31
#define BT_PROTO_HCI 1
#define BT_HCIDEVUP   _IOW('H', 201, int)
#define BT_HCIINQUIRY _IOR('H', 240, int)
#define BT_SOL_HCI 0
#define BT_HCI_FILTER 2

struct bt_sockaddr_hci {
 sa_family_t hci_family;
 uint16_t hci_dev;
 uint16_t hci_channel;
};

struct bt_hci_filter {
 uint32_t type_mask;
 uint32_t event_mask[2];
 uint16_t opcode;
};

struct bt_inquiry_info {
 uint8_t bdaddr[6];
 uint8_t pscan_rep_mode;
 uint8_t pscan_period_mode;
 uint8_t pscan_mode;
 uint8_t dev_class[3];
 uint16_t clock_offset;
} __attribute__((packed));

struct bt_inquiry_req {
 uint16_t dev_id;
 uint16_t flags;
 uint8_t lap[3];
 uint8_t length;
 uint8_t num_rsp;
};

struct bt_dev_entry {
 char name[48];
 char addr[20];
 char cls[28];
};

struct bt_scan_result {
 int hci_ok;
 int count;
 char local_addr[24];
 char status[96];
 struct bt_dev_entry devs[BT_MAX_DEVS];
};

static int bt_screen;
static int bt_scanning;
static pid_t bt_pid = -1;
static int bt_pipe = -1;
static time_t bt_scan_deadline;
static struct bt_scan_result bt_data;

static void bt_read_probe_info(struct bt_scan_result *r)
{
 FILE *f = fopen("/run/pd10/bt-probe.txt", "r");
 if (!f) return;
 char line[256];
 while (fgets(line, sizeof line, f)) {
  if (strstr(line, "HCI_FOUND=1")) r->hci_ok = 1;
  char *bd = strstr(line, "bdaddr=");
  if (bd) {
   bd += 7;
   size_t n = 0;
   while (n < 17 && bd[n] && bd[n] != ' ' && bd[n] != '\n' && bd[n] != '\r') n++;
   if (n > 0) snprintf(r->local_addr, sizeof r->local_addr, "%.*s", (int)n, bd);
  }
 }
 fclose(f);
}

static const char *bt_cod_major_label(unsigned cod)
{
 switch ((cod >> 8) & 0x1fU) {
 case 1: return "Komputer";
 case 2: return "Telefon";
 case 3: return "Siec";
 case 4: return "Audio/Wideo";
 case 5: return "Peryferia";
 case 6: return "Obraz";
 case 7: return "Wearable";
 case 8: return "Zabawka";
 case 9: return "Zdrowie";
 default: return "Urzadzenie";
 }
}

static void bt_sanitize_name(const uint8_t *src, size_t max_len, char *dst, size_t dst_cap)
{
 size_t o = 0;
 for (size_t i = 0; i < max_len && src[i] && o + 1 < dst_cap; i++) {
  unsigned char c = src[i];
  if (c >= 0x20 && c != 0x7f) dst[o++] = (char)c;
 }
 while (o > 0 && dst[o - 1] == ' ') o--;
 dst[o] = 0;
}

static void bt_query_remote_name(int fd, const struct bt_inquiry_info *inf, char *out, size_t out_cap)
{
 out[0] = 0;
 uint16_t clk = (uint16_t)(inf->clock_offset | 0x8000U);
 uint8_t req[14] = {
  0x01, 0x19, 0x04, 10,
  inf->bdaddr[0], inf->bdaddr[1], inf->bdaddr[2],
  inf->bdaddr[3], inf->bdaddr[4], inf->bdaddr[5],
  inf->pscan_rep_mode, 0x00,
  (uint8_t)(clk & 0xffU), (uint8_t)((clk >> 8) & 0xffU)
 };
 if (write(fd, req, sizeof req) != (ssize_t)sizeof req) return;

 struct timespec t0, now;
 clock_gettime(CLOCK_MONOTONIC, &t0);
 int64_t end_ms = (int64_t)t0.tv_sec * 1000 + t0.tv_nsec / 1000000 + 1500;
 for (;;) {
  clock_gettime(CLOCK_MONOTONIC, &now);
  int64_t left = end_ms - ((int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000);
  if (left <= 0) break;
  struct pollfd p = { .fd = fd, .events = POLLIN };
  int prc = poll(&p, 1, (int)left);
  if (prc < 0 && errno == EINTR) continue;
  if (prc <= 0 || !(p.revents & POLLIN)) break;
  uint8_t ev[264];
  ssize_t nr = read(fd, ev, sizeof ev);
  if (nr < 4 || ev[0] != 0x04) continue;
  /* EVT_CMD_STATUS (0x0f) for Remote Name Request (0x0419) */
  if (ev[1] == 0x0f && nr >= 7 && ev[5] == 0x19 && ev[6] == 0x04) {
   if (ev[3] != 0x00) return;
   continue;
  }
  /* EVT_REMOTE_NAME_REQ_COMPLETE (0x07): status(1) + bdaddr(6) + name(248) */
  if (ev[1] == 0x07 && nr >= 10 && !memcmp(ev + 4, inf->bdaddr, 6)) {
   if (ev[3] == 0x00 && nr > 10)
    bt_sanitize_name(ev + 10, (size_t)(nr - 10), out, out_cap);
   return;
  }
 }
 /* Cancel timed-out paging and briefly drain completion so radio stays clean. */
 uint8_t cancel[10] = {
  0x01, 0x1a, 0x04, 6,
  inf->bdaddr[0], inf->bdaddr[1], inf->bdaddr[2],
  inf->bdaddr[3], inf->bdaddr[4], inf->bdaddr[5]
 };
 if (write(fd, cancel, sizeof cancel) == (ssize_t)sizeof cancel) {
  struct pollfd cp = { .fd = fd, .events = POLLIN };
  for (int c = 0; c < 4 && poll(&cp, 1, 150) > 0 && (cp.revents & POLLIN); c++) {
   uint8_t cev[264];
   ssize_t cnr = read(fd, cev, sizeof cev);
   if (cnr >= 4 && cev[0] == 0x04 && cev[1] == 0x07) break;
  }
 }
}

static int bt_send_le_cmd(int fd, uint16_t opcode, const uint8_t *params, uint8_t plen, int timeout_ms)
{
 uint8_t pkt[32];
 if (plen > sizeof(pkt) - 4) return -1;
 pkt[0] = 0x01;
 pkt[1] = (uint8_t)(opcode & 0xffU);
 pkt[2] = (uint8_t)((opcode >> 8) & 0xffU);
 pkt[3] = plen;
 if (plen && params) memcpy(pkt + 4, params, plen);
 if (write(fd, pkt, (size_t)(4 + plen)) != (ssize_t)(4 + plen)) return -1;
 struct timespec t0, now;
 clock_gettime(CLOCK_MONOTONIC, &t0);
 int64_t end_ms = (int64_t)t0.tv_sec * 1000 + t0.tv_nsec / 1000000 + timeout_ms;
 for (;;) {
  clock_gettime(CLOCK_MONOTONIC, &now);
  int64_t left = end_ms - ((int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000);
  if (left <= 0) return -2;
  struct pollfd p = { .fd = fd, .events = POLLIN };
  int prc = poll(&p, 1, (int)left);
  if (prc < 0 && errno == EINTR) continue;
  if (prc <= 0 || !(p.revents & POLLIN)) return -2;
  uint8_t ev[264];
  ssize_t nr = read(fd, ev, sizeof ev);
  if (nr < 7 || ev[0] != 0x04) continue;
  if (ev[1] == 0x0e && ev[4] == pkt[1] && ev[5] == pkt[2]) return (int)ev[6];
  if (ev[1] == 0x0f && ev[5] == pkt[1] && ev[6] == pkt[2]) return (int)ev[3];
 }
}

static void bt_parse_ad_name(const uint8_t *ad, size_t len, char *out, size_t out_cap)
{
 size_t i = 0;
 while (i < len) {
  uint8_t flen = ad[i];
  if (flen == 0 || i + 1 + flen > len) break;
  uint8_t ftype = ad[i + 1];
  if ((ftype == 0x09 || ftype == 0x08) && flen > 1) {
   bt_sanitize_name(ad + i + 2, (size_t)(flen - 1), out, out_cap);
   if (ftype == 0x09 && out[0]) return;
  }
  i += (size_t)(1 + flen);
 }
}

static int bt_do_le_scan(int fd, struct bt_scan_result *r)
{
 struct bt_sockaddr_hci sa = { .hci_family = BT_AF_BLUETOOTH, .hci_dev = 0, .hci_channel = 0 };
 struct bt_hci_filter flt;
 memset(&flt, 0, sizeof flt);
 flt.type_mask = 1U << 4; /* HCI_EVENT_PKT */
 flt.event_mask[0] = (1U << 0x0e) | (1U << 0x0f);
 flt.event_mask[1] = 1U << (0x3e - 32); /* EVT_LE_META_EVENT */
 (void)bind(fd, (struct sockaddr *)&sa, sizeof sa);
 if (setsockopt(fd, BT_SOL_HCI, BT_HCI_FILTER, &flt, sizeof flt) < 0) return -1;

 /* Ensure any previous LE scan is off, then configure passive LE scan (window=0x30, interval=0x60). */
 uint8_t dis[2] = { 0x00, 0x00 };
 (void)bt_send_le_cmd(fd, 0x200cU, dis, 2, 300);
 uint8_t sp[7] = { 0x00, 0x60, 0x00, 0x30, 0x00, 0x00, 0x00 };
 int rc = bt_send_le_cmd(fd, 0x200bU, sp, 7, 500);
 if (rc != 0) return rc;
 uint8_t en[2] = { 0x01, 0x01 };
 rc = bt_send_le_cmd(fd, 0x200cU, en, 2, 500);
 if (rc != 0) return rc;

 int added = 0;
 struct timespec t0, now;
 clock_gettime(CLOCK_MONOTONIC, &t0);
 int64_t end_ms = (int64_t)t0.tv_sec * 1000 + t0.tv_nsec / 1000000 + 2500;
 while (r->count < BT_MAX_DEVS) {
  clock_gettime(CLOCK_MONOTONIC, &now);
  int64_t left = end_ms - ((int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000);
  if (left <= 0) break;
  struct pollfd p = { .fd = fd, .events = POLLIN };
  int prc = poll(&p, 1, (int)left);
  if (prc < 0 && errno == EINTR) continue;
  if (prc <= 0 || !(p.revents & POLLIN)) break;
  uint8_t ev[264];
  ssize_t nr = read(fd, ev, sizeof ev);
  if (nr < 15 || ev[0] != 0x04 || ev[1] != 0x3e || ev[3] != 0x02) continue;
  uint8_t nrep = ev[4];
  size_t off = 5;
  for (uint8_t k = 0; k < nrep && off + 10 <= (size_t)nr; k++) {
   const uint8_t *a = ev + off + 2;
   uint8_t dlen = ev[off + 8];
   if (off + 9 + dlen + 1 > (size_t)nr) break;
   const uint8_t *ad = ev + off + 9;
   int8_t rssi = (int8_t)ev[off + 9 + dlen];
   off += (size_t)(10 + dlen);
   char mac[20];
   snprintf(mac, sizeof mac, "%02X:%02X:%02X:%02X:%02X:%02X",
            a[5], a[4], a[3], a[2], a[1], a[0]);
   int existing = -1;
   for (int j = 0; j < r->count; j++) {
    if (!strcmp(r->devs[j].addr, mac)) { existing = j; break; }
   }
   char nm[48] = "";
   bt_parse_ad_name(ad, dlen, nm, sizeof nm);
   if (existing >= 0) {
    if (!r->devs[existing].name[0] && nm[0])
     snprintf(r->devs[existing].name, sizeof r->devs[existing].name, "%s", nm);
    continue;
   }
   if (r->count >= BT_MAX_DEVS) break;
   int idx = r->count++;
   snprintf(r->devs[idx].addr, sizeof r->devs[idx].addr, "%s", mac);
   snprintf(r->devs[idx].name, sizeof r->devs[idx].name, "%s", nm);
   snprintf(r->devs[idx].cls, sizeof r->devs[idx].cls, "BLE (%d dBm)", (int)rssi);
   added++;
  }
 }
 (void)bt_send_le_cmd(fd, 0x200cU, dis, 2, 300);
 return added;
}

static struct bt_scan_result bt_do_scan(void)
{
 struct bt_scan_result r;
 memset(&r, 0, sizeof r);
 snprintf(r.local_addr, sizeof r.local_addr, "brak");
 bt_read_probe_info(&r);

 int fd = socket(BT_AF_BLUETOOTH, SOCK_RAW | SOCK_CLOEXEC, BT_PROTO_HCI);
 if (fd < 0) {
  snprintf(r.status, sizeof r.status, "Brak gniazda HCI (errno=%d)", errno);
  return r;
 }
 int up_rc = ioctl(fd, BT_HCIDEVUP, 0);
 int up_err = up_rc < 0 ? errno : 0;
 if (up_rc < 0 && up_err != EALREADY) {
  snprintf(r.status, sizeof r.status, "hci0 nieaktywne (HCIDEVUP errno=%d)", up_err);
  close(fd);
  return r;
 }
 r.hci_ok = 1;

 size_t buf_sz = sizeof(struct bt_inquiry_req) + BT_MAX_DEVS * sizeof(struct bt_inquiry_info);
 uint8_t *buf = calloc(1, buf_sz);
 if (!buf) {
  snprintf(r.status, sizeof r.status, "Brak pamieci na skan HCI");
  close(fd);
  return r;
 }
 struct bt_inquiry_req *req = (struct bt_inquiry_req *)buf;
 req->dev_id = 0;
 req->flags = 1; /* IREQ_CACHE_FLUSH */
 req->lap[0] = 0x33; req->lap[1] = 0x8b; req->lap[2] = 0x9e;
 req->length = 6; /* ~7.68s Classic inquiry (better margin with active Wi-Fi coex) */
 req->num_rsp = BT_MAX_DEVS;

 int inq_rc = ioctl(fd, BT_HCIINQUIRY, (unsigned long)buf);
 int inq_err = inq_rc < 0 ? errno : 0;
 int n = 0;
 if (inq_rc >= 0) {
  n = req->num_rsp;
  if (n > BT_MAX_DEVS) n = BT_MAX_DEVS;
  struct bt_inquiry_info *info = (struct bt_inquiry_info *)(buf + sizeof(*req));

  int name_ok = 0;
  if (n > 0) {
   struct bt_sockaddr_hci sa = { .hci_family = BT_AF_BLUETOOTH, .hci_dev = 0, .hci_channel = 0 };
   struct bt_hci_filter flt;
   memset(&flt, 0, sizeof flt);
   flt.type_mask = 1U << 4; /* HCI_EVENT_PKT */
   flt.event_mask[0] = (1U << 0x07) | (1U << 0x0f);
   if (bind(fd, (struct sockaddr *)&sa, sizeof sa) == 0 &&
       setsockopt(fd, BT_SOL_HCI, BT_HCI_FILTER, &flt, sizeof flt) == 0)
    name_ok = 1;
  }
  struct timespec t_start, t_now;
  clock_gettime(CLOCK_MONOTONIC, &t_start);
  for (int i = 0; i < n; i++) {
   const uint8_t *a = info[i].bdaddr;
   snprintf(r.devs[i].addr, sizeof r.devs[i].addr, "%02X:%02X:%02X:%02X:%02X:%02X",
            a[5], a[4], a[3], a[2], a[1], a[0]);
   unsigned cod = ((unsigned)info[i].dev_class[2] << 16) |
                  ((unsigned)info[i].dev_class[1] << 8) |
                  (unsigned)info[i].dev_class[0];
   snprintf(r.devs[i].cls, sizeof r.devs[i].cls, "%s (0x%06x)", bt_cod_major_label(cod), cod);
   if (name_ok) {
    clock_gettime(CLOCK_MONOTONIC, &t_now);
    if (t_now.tv_sec - t_start.tv_sec < 8)
     bt_query_remote_name(fd, &info[i], r.devs[i].name, sizeof r.devs[i].name);
   }
  }
  r.count = n;
 }
 free(buf);

 int le_added = 0;
 if (r.count < BT_MAX_DEVS) {
  int le_fd = socket(BT_AF_BLUETOOTH, SOCK_RAW | SOCK_CLOEXEC, BT_PROTO_HCI);
  if (le_fd >= 0) {
   le_added = bt_do_le_scan(le_fd, &r);
   close(le_fd);
  }
 }
 close(fd);

 FILE *lf = fopen("/run/pd10/bt-scan.txt", "w");
 if (lf) {
  fprintf(lf, "CLASSIC_RC=%d CLASSIC_ERR=%d CLASSIC_N=%d LE_RC=%d TOTAL=%d\n",
          inq_rc, inq_err, n, le_added, r.count);
  fclose(lf);
 }

 if (r.count > 0) snprintf(r.status, sizeof r.status, "Znaleziono urzadzen: %d", r.count);
 else if (inq_rc < 0) snprintf(r.status, sizeof r.status, "Blad skanowania HCI (errno=%d)", inq_err);
 else snprintf(r.status, sizeof r.status, "Brak urzadzen BT/BLE w zasiegu");
 return r;
}

static void bt_ui_start_scan(void)
{
 if (bt_pid > 0) return;
 int f[2];
 if (pipe(f)) return;
 fcntl(f[0], F_SETFL, O_NONBLOCK);
 fcntl(f[0], F_SETFD, FD_CLOEXEC);
 fcntl(f[1], F_SETFD, FD_CLOEXEC);
 pid_t pid = fork();
 if (pid < 0) { close(f[0]); close(f[1]); return; }
 if (!pid) {
  close(f[0]);
  struct bt_scan_result r = bt_do_scan();
  ssize_t n;
  do { n = write(f[1], &r, sizeof r); } while (n < 0 && errno == EINTR);
  close(f[1]);
  _exit(0);
 }
 close(f[1]);
 bt_pipe = f[0];
 bt_pid = pid;
 bt_scanning = 1;
 struct timespec ts;
 clock_gettime(CLOCK_MONOTONIC, &ts);
 bt_scan_deadline = ts.tv_sec + 25;
 snprintf(bt_data.status, sizeof bt_data.status, "Skanowanie Bluetooth Classic + BLE (hci0)...");
}

static int bt_ui_poll(void)
{
 if (bt_pid < 0 || bt_pipe < 0) return 0;
 struct bt_scan_result r;
 ssize_t n = read(bt_pipe, &r, sizeof r);
 if (n < 0 && (errno == EAGAIN || errno == EINTR)) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  if (bt_scan_deadline > 0 && ts.tv_sec >= bt_scan_deadline) {
   kill(bt_pid, SIGKILL);
   close(bt_pipe);
   bt_pipe = -1;
   while (waitpid(bt_pid, NULL, 0) < 0 && errno == EINTR) {}
   bt_pid = -1;
   bt_scanning = 0;
   snprintf(bt_data.status, sizeof bt_data.status, "Przekroczono czas skanowania BT");
   return 1;
  }
  return 0;
 }
 close(bt_pipe);
 bt_pipe = -1;
 while (waitpid(bt_pid, NULL, 0) < 0 && errno == EINTR) {}
 bt_pid = -1;
 bt_scanning = 0;
 if (n == (ssize_t)sizeof r) bt_data = r;
 else snprintf(bt_data.status, sizeof bt_data.status, "Blad odczytu wyniku skanu BT");
 return 1;
}

static void bt_ui_open(void)
{
 bt_screen = 1;
 if (!bt_data.local_addr[0]) {
  memset(&bt_data, 0, sizeof bt_data);
  snprintf(bt_data.local_addr, sizeof bt_data.local_addr, "brak");
  bt_read_probe_info(&bt_data);
 }
 bt_ui_start_scan();
}

static void bt_ui_render(void)
{
 uint16_t white = rgb(235, 246, 251), muted = rgb(157, 181, 198);
 uint16_t sky = rgb(56, 189, 248), emerald = rgb(52, 211, 153);
 uint16_t card_fill = rgb(15, 23, 42), card_brd = rgb(148, 163, 184);

 bento_sub_bg();
 bento_fill_rr(0, 0, W, 76, 0, rgb(9, 14, 26), 192U);
 bento_hline(0, 76, W, card_brd, 48U);
 text_clip(28, 14, "Bluetooth (MT6620 / hci0)", 2, white, 24, 8, 620, 50);
 text_clip(28, 50, "Wyszukiwanie urzadzen w zasiegu przez interfejs HCI", 1, muted, 24, 46, 680, 72);
 wifi_button(688, 16, 148, 44, bt_scanning ? "SKAN..." : "SZUKAJ", 1, 2);
 wifi_button(850, 16, 142, 44, "WRÓĆ", 0, 2);

 bento_glass(24, 92, W - 48, 76, 16, card_fill, 168U, sky, 80U);
 char hdr[128];
 snprintf(hdr, sizeof hdr, "Adapter: %s   MAC: %s",
          bt_data.hci_ok ? "hci0 (aktywny)" : "hci0 (sprawdz status)", bt_data.local_addr);
 text_clip(42, 106, hdr, 1, white, 38, 100, W - 40, 132);
 text_clip(42, 134, bt_data.status[0] ? bt_data.status : "Dotknij SZUKAJ, aby rozpoczac skan", 1,
           bt_scanning ? sky : emerald, 38, 130, W - 40, 160);

 bento_glass(24, 184, W - 48, 376, 16, card_fill, 156U, card_brd, 60U);
 text_clip(54, 198, "Nazwa urzadzenia", 1, muted, 48, 194, 410, 224);
 text_clip(420, 198, "Adres MAC", 1, muted, 414, 194, 675, 224);
 text_clip(685, 198, "Klasa", 1, muted, 680, 194, W - 48, 224);
 if (bt_data.count == 0) {
  text_clip(54, 248, bt_scanning ? "Trwa skanowanie (~5-10 s)..." : "Brak wykrytych urzadzen", 1, white, 48, 240, W - 48, 280);
 } else {
  int show = bt_data.count > 8 ? 8 : bt_data.count;
  for (int i = 0; i < show; i++) {
   int y = 232 + i * 38;
   bento_fill_rr(40, y, W - 80, 32, 8, rgb(22, 34, 58), 180U);
   const char *dname = bt_data.devs[i].name[0] ? bt_data.devs[i].name : "(brak nazwy)";
   text_clip(54, y + 8, dname, 1, bt_data.devs[i].name[0] ? white : muted, 50, y + 4, 410, y + 30);
   text_clip(420, y + 8, bt_data.devs[i].addr, 1, sky, 414, y + 4, 675, y + 30);
   text_clip(685, y + 8, bt_data.devs[i].cls, 1, muted, 680, y + 4, W - 50, y + 30);
  }
 }
 text_clip(24, 572, "PD10 TabletOS • Bluetooth HCI Inquiry", 1, muted, 20, 566, 990, 594);
}

static void bt_ui_touch(int x, int y)
{
 if (hit(x, y, 850, 16, 142, 44)) { bt_screen = 0; return; }
 if (hit(x, y, 688, 16, 148, 44)) { bt_ui_start_scan(); return; }
}

#endif
