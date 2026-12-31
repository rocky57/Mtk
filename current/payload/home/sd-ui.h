/* SPDX-License-Identifier: GPL-2.0-only */
/* SD card health status & check/repair screen for PD10 Nano Home (1024x600).
 * Never mounts or accesses /dev/mmcblk* or /mnt/logcard directly; communicates
 * exclusively with usb-storage.sh via atomic files in /run/pd10/. */
#ifndef NANO_SD_UI_H
#define NANO_SD_UI_H

struct sd_health_state {
 char status[24];
 char dev[48];
 char fs[16];
 char mount_st[16];
 char detail[160];
 char check_status[160];
 int dirty;
 int io_err;
 int fat_err;
};

static int sd_screen;
static struct sd_health_state sd_health = {
 .status = "UNKNOWN",
 .dev = "none",
 .fs = "-",
 .mount_st = "-",
 .detail = "Oczekiwanie na raport stanu karty SD...",
 .check_status = "Kliknij 'SPRAWDŹ KARTĘ SD', aby uruchomić weryfikację (RO)."
};
static const char *sd_health_path = "/run/pd10/sd-health.txt";
static const char *sd_check_status_path = "/run/pd10/sd-check-status.txt";
static const char *sd_check_req_path = "/run/pd10/sd-check-request";

static int sd_ui_has_error(void) {
 return strcmp(sd_health.status, "ERROR") == 0 ||
        strcmp(sd_health.status, "WARN") == 0 ||
        sd_health.dirty != 0 || sd_health.io_err > 0 || sd_health.fat_err > 0;
}

static int sd_ui_read_reg(const char *path, char *buf, size_t cap) {
 if (!path || !buf || cap < 2U) return 0;
 buf[0] = 0;
 int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
 if (fd < 0) return 0;
 struct stat st;
 if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0) {
  close(fd);
  return 0;
 }
 size_t used = 0;
 while (used + 1U < cap) {
  ssize_t n = read(fd, buf + used, cap - 1U - used);
  if (n < 0 && errno == EINTR) continue;
  if (n <= 0) break;
  used += (size_t)n;
 }
 close(fd);
 buf[used] = 0;
 for (size_t i = 0; i < used; i++) {
  unsigned char c = (unsigned char)buf[i];
  if ((c < 32U && c != '\n') || c == 127U) buf[i] = ' ';
 }
 return used > 0;
}

static int sd_ui_poll(void) {
 struct sd_health_state next = sd_health;
 char raw[1024];
 if (sd_ui_read_reg(sd_health_path, raw, sizeof raw)) {
  char *save = NULL;
  for (char *line = strtok_r(raw, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
   if (!strncmp(line, "STATUS=", 7)) snprintf(next.status, sizeof next.status, "%.23s", line + 7);
   else if (!strncmp(line, "DEV=", 4)) snprintf(next.dev, sizeof next.dev, "%.47s", line + 4);
   else if (!strncmp(line, "FS=", 3)) snprintf(next.fs, sizeof next.fs, "%.15s", line + 3);
   else if (!strncmp(line, "MOUNT=", 6)) snprintf(next.mount_st, sizeof next.mount_st, "%.15s", line + 6);
   else if (!strncmp(line, "DETAIL=", 7)) snprintf(next.detail, sizeof next.detail, "%.159s", line + 7);
   else if (!strncmp(line, "DIRTY=", 6)) next.dirty = atoi(line + 6) != 0 ? 1 : 0;
   else if (!strncmp(line, "IO_ERR=", 7)) next.io_err = atoi(line + 7);
   else if (!strncmp(line, "FAT_ERR=", 8)) next.fat_err = atoi(line + 8);
  }
 }
 char cstat[160];
 if (sd_ui_read_reg(sd_check_status_path, cstat, sizeof cstat)) {
  cstat[strcspn(cstat, "\r\n")] = 0;
  if (cstat[0]) snprintf(next.check_status, sizeof next.check_status, "%.159s", cstat);
 }
 int changed = memcmp(&next, &sd_health, sizeof next) != 0;
 sd_health = next;
 return changed;
}

static int sd_ui_request(const char *mode) {
 if (!mode || (strcmp(mode, "verify") != 0 && strcmp(mode, "repair") != 0)) return 0;
 char tmp[PATH_MAX];
 int n = snprintf(tmp, sizeof tmp, "%s.tmp", sd_check_req_path);
 if (n < 0 || (size_t)n >= sizeof tmp) return 0;
 unlink(tmp);
 int fd = open(tmp, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
 if (fd < 0) return 0;
 size_t len = strlen(mode);
 ssize_t w1 = write(fd, mode, len);
 ssize_t w2 = write(fd, "\n", 1);
 int c_rc = close(fd);
 if (w1 != (ssize_t)len || w2 != 1 || c_rc != 0 || rename(tmp, sd_check_req_path) != 0) {
  unlink(tmp);
  return 0;
 }
 snprintf(sd_health.check_status, sizeof sd_health.check_status, "%s",
          !strcmp(mode, "repair")
           ? "Wysłano żądanie naprawy karty SD (czeka na usb-storage)..."
           : "Wysłano żądanie sprawdzenia karty SD (RO)...");
 return 1;
}

static void sd_ui_open(void) {
 sd_ui_poll();
 sd_screen = 1;
}

static void sd_ui_render(void) {
 uint16_t white = rgb(235, 246, 251), muted = rgb(157, 181, 198);
 uint16_t sky = rgb(56, 189, 248), emerald = rgb(52, 211, 153);
 uint16_t amber = rgb(251, 191, 36), coral = rgb(248, 113, 113);
 uint16_t card_fill = rgb(15, 23, 42), card_brd = rgb(148, 163, 184);

 int is_err = (strcmp(sd_health.status, "ERROR") == 0);
 int is_warn = (strcmp(sd_health.status, "WARN") == 0 || sd_health.dirty || sd_health.io_err > 0 || sd_health.fat_err > 0);
 uint16_t st_col = is_err ? coral : is_warn ? amber : (strcmp(sd_health.status, "OK") == 0 ? emerald : sky);
 const char *st_label = is_err ? "BŁĄD KARTY SD" :
                        is_warn ? "WYKRYTO OSTRZEŻENIA" :
                        strcmp(sd_health.status, "OK") == 0 ? "KARTA SD SPRAWNA" :
                        strcmp(sd_health.status, "NO_CARD") == 0 ? "BRAK KARTY SD" :
                        strcmp(sd_health.status, "USB_PC") == 0 ? "TRYB USB (WŁAŚCICIEL PC)" : "OCZEKIWANIE";

 bento_sub_bg();
 bento_fill_rr(0, 0, W, 76, 0, rgb(9, 14, 26), 192U);
 bento_hline(0, 76, W, card_brd, 48U);
 text_clip(28, 14, "Karta pamięci SD — diagnostyka", 2, white, 24, 8, 820, 50);
 text_clip(28, 50, "Automatyczna kontrola błędów FAT/I/O oraz ręczna weryfikacja i naprawa", 1, muted, 24, 46, 820, 72);
 wifi_button(850, 16, 142, 44, "WRÓĆ", 0, 2);

 /* Main health summary card */
 bento_glass(32, 94, 960, 164, 16, card_fill, 178U, st_col, 110U);
 bento_fill_rr(50, 96, 96, 4, 2, st_col, 240U);
 text_clip(50, 114, st_label, 2, st_col, 46, 108, 660, 154);

 char meta[160];
 snprintf(meta, sizeof meta, "Urządzenie: %s   •   FS: %s   •   Montowanie: %s",
          sd_health.dev, sd_health.fs, sd_health.mount_st);
 text_clip(50, 160, meta, 1, white, 46, 154, 976, 184);

 char cnts[160];
 snprintf(cnts, sizeof cnts, "Dirty bit: %s   •   Błędy I/O (dmesg): %d   •   Błędy FAT (dmesg): %d",
          sd_health.dirty ? "TAK (wymaga sprawdzenia)" : "NIE",
          sd_health.io_err, sd_health.fat_err);
 text_clip(50, 188, cnts, 1, (sd_health.dirty || sd_health.io_err > 0 || sd_health.fat_err > 0) ? amber : muted,
           46, 184, 976, 212);

 text_wrap_clip(50, 218, sd_health.detail, 1, white, 90, 2, 46, 214, 976, 254);

 /* Check/repair status card */
 bento_glass(32, 274, 960, 94, 16, card_fill, 172U, card_brd, 68U);
 text_clip(50, 288, "Ostatni wynik sprawdzenia / naprawy (usb-storage):", 1, sky, 46, 284, 976, 312);
 text_wrap_clip(50, 316, sd_health.check_status, 1, white, 90, 2, 46, 312, 976, 362);

 /* Action buttons */
 wifi_button(32, 388, 308, 58, "SPRAWDŹ KARTĘ SD (RO)", !(is_err || is_warn), 1);
 wifi_button(358, 388, 308, 58, "NAPRAW BŁĘDY (FAT)", is_err || is_warn, 1);
 wifi_button(684, 388, 308, 58, "ODŚWIEŻ STAN", 0, 1);

 text_wrap_clip(32, 468,
  "Sprawdzanie RO nigdy nie modyfikuje karty (bramka CID pozostaje zablokowana). "
  "Naprawa FAT wymaga odłączenia kabla USB od komputera i obecności narzędzia fsck.fat.",
  1, muted, 92, 3, 28, 464, 992, 540);
 text_clip(32, 558, "Wyłączny właściciel SD: pd10-usb-storage.sh • Automatyczny test przy błędzie montowania lub I/O", 1, muted, 28, 552, 992, 588);
}

static void sd_ui_touch(int x, int y) {
 if (hit(x, y, 850, 16, 142, 44)) { sd_screen = 0; return; }
 if (hit(x, y, 32, 388, 308, 58)) {
  if (!sd_ui_request("verify"))
   snprintf(sd_health.check_status, sizeof sd_health.check_status, "Błąd zapisu żądania sprawdzenia SD");
  return;
 }
 if (hit(x, y, 358, 388, 308, 58)) {
  if (!sd_ui_request("repair"))
   snprintf(sd_health.check_status, sizeof sd_health.check_status, "Błąd zapisu żądania naprawy SD");
  return;
 }
 if (hit(x, y, 684, 388, 308, 58)) {
  sd_ui_poll();
  return;
 }
}

#endif
