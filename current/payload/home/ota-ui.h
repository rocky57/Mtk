/* SPDX-License-Identifier: GPL-2.0-only */
/* Native touchscreen UI for RAM-only GitHub Hot-OTA (Option B).
 * Communicates with nano-net via private 0600 mailbox /run/pd10/ota-action
 * and polls /run/pd10/ota-status.txt without blocking UI or offline alarm. */
#ifndef NANO_OTA_UI_H
#define NANO_OTA_UI_H

static int ota_screen, ota_ui_pending;
static unsigned ota_ui_serial;
static time_t ota_ui_deadline;
static char ota_ui_id[40];
static char ota_ui_hint[128] = "Gotowe do sprawdzenia aktualizacji z GitHub.";
static char ota_live_status[256] = "OTA IDLE: oczekiwanie na nano-net";

static void ota_ui_open(void) {
 ota_screen = 1;
 if (!ota_ui_pending)
  snprintf(ota_ui_hint, sizeof ota_ui_hint, "Sprawdź lub zainstaluj pakiet OTA (tylko RAM).");
}

static void ota_ui_close(void) { ota_screen = 0; }

static void ota_ui_remove_unclaimed(void) {
 char body[128], target[PATH_MAX], prefix[64];
 struct stat st, current;
 if (!music_read("ota-action", body, sizeof body, &st) || st.st_uid != geteuid() ||
     (st.st_mode & 07777) != 0600) return;
 snprintf(prefix, sizeof prefix, "PD10OTA 1 %.39s ", ota_ui_id);
 if (strncmp(body, prefix, strlen(prefix)) != 0) return;
 if (!music_path(target, sizeof target, "ota-action") ||
     lstat(target, &current) || current.st_dev != st.st_dev || current.st_ino != st.st_ino) return;
 (void)unlink(target);
}

static int ota_ui_send(const char *cmd) {
 if (ota_ui_pending) {
  snprintf(ota_ui_hint, sizeof ota_ui_hint, "Poprzednie żądanie OTA nadal trwa...");
  return 0;
 }
 char target[PATH_MAX], tmp[PATH_MAX], body[128];
 if (!music_path(target, sizeof target, "ota-action") ||
     !music_path(tmp, sizeof tmp, ".ota-action.XXXXXX")) {
  snprintf(ota_ui_hint, sizeof ota_ui_hint, "Błąd ścieżki skrzynki OTA");
  return 0;
 }
 snprintf(ota_ui_id, sizeof ota_ui_id, "u%lu_%u", (unsigned long)getpid(), ++ota_ui_serial);
 int n = snprintf(body, sizeof body, "PD10OTA 1 %.39s %.15s\n", ota_ui_id, cmd);
 if (n <= 0 || (size_t)n >= sizeof body) return 0;
 int fd = mkstemp(tmp), ok = fd >= 0;
 if (ok) {
  ok = !fchmod(fd, 0600);
  size_t off = 0;
  while (ok && off < (size_t)n) {
   ssize_t z = write(fd, body + off, (size_t)n - off);
   if (z < 0 && errno == EINTR) continue;
   if (z <= 0) ok = 0; else off += (size_t)z;
  }
  if (close(fd)) ok = 0;
 }
 if (!ok || rename(tmp, target) != 0) {
  if (tmp[0]) (void)unlink(tmp);
  snprintf(ota_ui_hint, sizeof ota_ui_hint, "Nie udało się wysłać żądania OTA");
  return 0;
 }
 ota_ui_pending = 1;
 ota_ui_deadline = music_now() + 15;
 snprintf(ota_ui_hint, sizeof ota_ui_hint, "%s",
          !strcmp(cmd, "FLASH_RECOVERY") ? "Wysłano żądanie zapisu RECOVERY (eMMC)..." :
          !strcmp(cmd, "APPLY") ? "Wysłano żądanie aktualizacji UI (RAM)..." : "Wysłano żądanie sprawdzenia GitHub...");
 return 1;
}

static int ota_ui_poll(void) {
 int changed = 0;
 char st_buf[256];
 if (music_read("ota-status.txt", st_buf, sizeof st_buf, NULL)) {
  st_buf[strcspn(st_buf, "\r\n")] = 0;
  if (st_buf[0] && strcmp(st_buf, ota_live_status) != 0) {
   snprintf(ota_live_status, sizeof ota_live_status, "%s", st_buf);
   changed = 1;
  }
 }
 if (!ota_ui_pending) return changed;
 char resp[128], rid[40] = "", result[24] = "";
 int end = 0;
 if (music_read("ota-response.txt", resp, sizeof resp, NULL) &&
     sscanf(resp, "PD10OTA 1 %39s %23s%n", rid, result, &end) == 2 &&
     strspn(resp + end, "\r\n ") == strlen(resp + end) &&
     !strcmp(rid, ota_ui_id)) {
  ota_ui_pending = 0;
  if (!strcmp(result, "QUEUED"))
   snprintf(ota_ui_hint, sizeof ota_ui_hint, "Zadanie OTA uruchomione w tle (patrz status powyżej).");
  else if (!strcmp(result, "BUSY"))
   snprintf(ota_ui_hint, sizeof ota_ui_hint, "OTA już pracuje — poczekaj na zakończenie.");
  else if (!strcmp(result, "OFFLINE"))
   snprintf(ota_ui_hint, sizeof ota_ui_hint, "Brak Wi-Fi — połącz się najpierw z siecią.");
  else
   snprintf(ota_ui_hint, sizeof ota_ui_hint, "Żądanie OTA odrzucone (%s).", result);
  return 1;
 }
 if (music_now() >= ota_ui_deadline) {
  ota_ui_remove_unclaimed();
  ota_ui_pending = 0;
  snprintf(ota_ui_hint, sizeof ota_ui_hint, "Brak odpowiedzi z usługi nano-net.");
  return 1;
 }
 return changed;
}

static void ota_ui_render(void) {
 uint16_t white = rgb(235, 246, 251), muted = rgb(157, 181, 198);
 uint16_t mint = rgb(120, 226, 188), warn = rgb(243, 181, 123);
 rect(0, 0, W, H, rgb(13, 25, 38));
 text(32, 20, "Aktualizacja OTA (GitHub)", 2, white);
 wifi_button(850, 18, 142, 48, "BACK", 0, 2);

 rect(32, 92, 960, 200, rgb(20, 38, 54));
 text(52, 108, "Źródło: github.com/rocky57/Mtk (pd10-ota-latest)", 1, mint);
 text(52, 134, "RAM: tylko UI. RECOVERY (eMMC): pełny obraz 6 MiB + podpis + readback SHA-256.", 1, muted);
 text(52, 166, "Status usługi:", 1, mint);
 text_wrap_clip(52, 192, ota_live_status, 1, white, 88, 3, 52, 188, 976, 276);

 wifi_button(32, 316, 464, 58, "SPRAWDŹ GITHUB", 0, 1);
 wifi_button(528, 316, 464, 58, "AKTUALIZUJ UI (RAM)", ota_ui_pending, 1);
 wifi_button(32, 388, 960, 60, "ZAINSTALUJ PEŁNY RECOVERY (eMMC)", ota_ui_pending, 1);

 text_wrap_clip(32, 464, ota_ui_hint, 1, warn, 92, 2, 32, 460, 992, 514);
 text(32, 528, "Bezpieczeństwo: BOOTIMG i ANDROID zablokowane w kernelu (tylko partycja RECOVERY).", 1, muted);
}

static void ota_ui_touch(int x, int y) {
 if (hit(x, y, 850, 18, 142, 48)) { ota_ui_close(); return; }
 if (hit(x, y, 32, 316, 464, 58)) { (void)ota_ui_send("CHECK"); return; }
 if (hit(x, y, 528, 316, 464, 58)) { (void)ota_ui_send("APPLY"); return; }
 if (hit(x, y, 32, 388, 960, 60)) { (void)ota_ui_send("FLASH_RECOVERY"); return; }
}

#endif
