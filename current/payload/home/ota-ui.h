/* SPDX-License-Identifier: GPL-2.0-only */
/* Native touchscreen UI for RAM-only GitHub Hot-OTA (Option B).
 * Communicates with nano-net via private 0600 mailbox /run/pd10/ota-action
 * and polls /run/pd10/ota-status.txt without blocking UI or offline alarm. */
#ifndef NANO_OTA_UI_H
#define NANO_OTA_UI_H

static int ota_screen, ota_ui_pending;
static char ota_ui_active_cmd[24];
static unsigned ota_ui_serial;
static time_t ota_ui_deadline;
static char ota_ui_id[40];
static char ota_build_info[96] = "Zainstalowany build: local";
static char ota_sd_backup_status[160] = "Kopia SD: kliknij ZAPISZ WI-FI + SMB NA SD (odłącz USB, wymagany PD10-LOG.OK).";
static char ota_ui_hint[128] = "Gotowe do sprawdzenia aktualizacji z GitHub.";
static char ota_live_status[256] = "OTA IDLE: oczekiwanie na nano-net";

static int ota_ui_refresh_build(void) {
 char tag[64] = "local", rev_raw[64] = "", rev[32] = "", next[96];
 if (music_read("build-tag.txt", tag, sizeof tag, NULL)) {
  tag[strcspn(tag, "\r\n")] = 0;
  if (!tag[0]) snprintf(tag, sizeof tag, "local");
 }
 if (music_read("runtime-revision.txt", rev_raw, sizeof rev_raw, NULL)) {
  rev_raw[strcspn(rev_raw, "\r\n")] = 0;
  if (!strncmp(rev_raw, "RUNTIME_REVISION=", 17) && rev_raw[17])
   snprintf(rev, sizeof rev, "%.31s", rev_raw + 17);
 }
 if (rev[0]) snprintf(next, sizeof next, "Zainstalowany build: %.44s (%.20s)", tag, rev);
 else snprintf(next, sizeof next, "Zainstalowany build: %.64s", tag);
 if (strcmp(next, ota_build_info) != 0) {
  snprintf(ota_build_info, sizeof ota_build_info, "%s", next);
  return 1;
 }
 return 0;
}

static int ota_ui_refresh_sd_backup(void) {
 char buf[160], next[160];
 if (!music_read("sd-config-backup.txt", buf, sizeof buf, NULL)) return 0;
 buf[strcspn(buf, "\r\n")] = 0;
 if (!buf[0]) return 0;
 snprintf(next, sizeof next, "Kopia SD: %.145s", buf);
 if (strcmp(next, ota_sd_backup_status) != 0) {
  snprintf(ota_sd_backup_status, sizeof ota_sd_backup_status, "%s", next);
  return 1;
 }
 return 0;
}

static void ota_ui_request_sd_backup(void) {
 char target[PATH_MAX], tmp[PATH_MAX];
 if (!music_path(target, sizeof target, "sd-config-backup-request") ||
     !music_path(tmp, sizeof tmp, ".sd-cfg-req.XXXXXX")) {
  snprintf(ota_ui_hint, sizeof ota_ui_hint, "Błąd ścieżki żądania kopii SD.");
  return;
 }
 int fd = mkstemp(tmp), ok = fd >= 0;
 if (ok) {
  ok = !fchmod(fd, 0600) && write(fd, "1\n", 2) == 2;
  if (close(fd)) ok = 0;
 }
 if (!ok || rename(tmp, target) != 0) {
  if (tmp[0]) (void)unlink(tmp);
  snprintf(ota_ui_hint, sizeof ota_ui_hint, "Nie udało się zlecić kopii Wi-Fi + SMB na SD.");
  return;
 }
 snprintf(ota_sd_backup_status, sizeof ota_sd_backup_status,
          "Kopia SD: zlecono zapis (odłącz kabel USB, karta SD z PD10-LOG.OK)...");
 snprintf(ota_ui_hint, sizeof ota_ui_hint,
          "Zlecono zrzut Wi-Fi + SMB na SD (nano-home.conf, pd10-smb-secret, pd10-wpa.conf).");
}

static void ota_ui_open(void) {
 ota_screen = 1;
 (void)ota_ui_refresh_build();
 (void)ota_ui_refresh_sd_backup();
 if (!ota_ui_pending)
  snprintf(ota_ui_hint, sizeof ota_ui_hint, "Sprawdź lub zainstaluj pakiet OTA albo zapisz kopię Wi-Fi/SMB na SD.");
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
 int n = snprintf(body, sizeof body, "PD10OTA 1 %.39s %.19s\n", ota_ui_id, cmd);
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
 snprintf(ota_ui_active_cmd, sizeof ota_ui_active_cmd, "%.23s", cmd);
 ota_ui_deadline = music_now() + 15;
 snprintf(ota_ui_hint, sizeof ota_ui_hint, "%s",
          !strcmp(cmd, "REBOOT_RECOVERY") ? "Restartuję tablet do trybu RECOVERY..." :
          !strcmp(cmd, "REBOOT") ? "Restartuję tablet (tryb normalny)..." :
          !strcmp(cmd, "SMB_APPLY") ? "Wysłano żądanie aktualizacji przez SMB..." :
         !strcmp(cmd, "FLASH_FULL_SYSTEM") ? "Wysłano żądanie pełnej aktualizacji (BOOTIMG + SYSTEM)..." :
         !strcmp(cmd, "FLASH_RECOVERY") ? "Wysłano żądanie zapisu RECOVERY (eMMC)..." :
          !strcmp(cmd, "APPLY") ? "Wysłano żądanie aktualizacji UI (RAM)..." : "Wysłano żądanie sprawdzenia GitHub...");
 return 1;
}

static int ota_ui_poll(void) {
 int changed = 0;
 if (ota_ui_refresh_build()) changed = 1;
 if (ota_ui_refresh_sd_backup()) changed = 1;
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
  ota_ui_active_cmd[0] = 0;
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
  ota_ui_active_cmd[0] = 0;
  snprintf(ota_ui_hint, sizeof ota_ui_hint, "Brak odpowiedzi z usługi nano-net.");
  return 1;
 }
 return changed;
}

static void ota_ui_render(void) {
 uint16_t white = rgb(235, 246, 251), muted = rgb(157, 181, 198);
 uint16_t mint = rgb(120, 226, 188), warn = rgb(243, 181, 123);
 bento_sub_bg();
 text(32, 20, "Aktualizacja OTA (GitHub)", 2, white);
 wifi_button(850, 18, 142, 48, "WRÓĆ", 0, 2);

 rect(32, 82, 960, 214, rgb(20, 38, 54));
 text(52, 94, ota_build_info, 1, mint);
 text(52, 120, "Źródło: github.com/rocky57/Mtk (pd10-ota-latest)", 1, muted);
 text(52, 144, "RAM: tylko UI. PEŁNY SYSTEM: BOOTIMG + SYSTEM SquashFS + readback SHA-256.", 1, muted);
 text(52, 172, "Status usługi:", 1, mint);
 text_wrap_clip(52, 196, ota_live_status, 1, white, 88, 3, 52, 192, 976, 286);

 wifi_button(32, 316, 464, 58, "SPRAWDŹ GITHUB", ota_ui_pending && !strcmp(ota_ui_active_cmd, "CHECK"), 1);
 wifi_button(528, 316, 226, 58, "AKTUALIZUJ (GITHUB)", ota_ui_pending && !strcmp(ota_ui_active_cmd, "APPLY"), 1);
 wifi_button(766, 316, 226, 58, "AKTUALIZUJ (SMB)", ota_ui_pending && !strcmp(ota_ui_active_cmd, "SMB_APPLY"), 1);
 wifi_button(32, 388, 360, 58, "PEŁNY SYSTEM (BOOT+SYS)", ota_ui_pending && !strcmp(ota_ui_active_cmd, "FLASH_FULL_SYSTEM"), 1);
 wifi_button(404, 388, 284, 58, "PEŁNY RECOVERY (eMMC)", ota_ui_pending && !strcmp(ota_ui_active_cmd, "FLASH_RECOVERY"), 1);
 wifi_button(700, 388, 292, 58, "KOPIA WI-FI/SMB NA SD", 0, 1);
 wifi_button(32, 456, 464, 48, "REBOOT (NORMAL)", ota_ui_pending && !strcmp(ota_ui_active_cmd, "REBOOT"), 1);
 wifi_button(528, 456, 464, 48, "REBOOT RECOVERY", ota_ui_pending && !strcmp(ota_ui_active_cmd, "REBOOT_RECOVERY"), 1);

 text_wrap_clip(32, 512, ota_ui_hint, 1, warn, 112, 2, 32, 510, 992, 544);
 text_wrap_clip(32, 546, ota_sd_backup_status, 1, mint, 112, 2, 32, 544, 992, 578);
 text(32, 580, "PEŁNY SYSTEM zapisuje BOOTIMG + SYSTEM SquashFS (Wi-Fi/state nietknięte) z readbackiem SHA-256.", 1, muted);
}

static void ota_ui_touch(int x, int y) {
 if (hit(x, y, 850, 18, 142, 48)) { ota_ui_close(); return; }
 if (hit(x, y, 32, 316, 464, 58)) { (void)ota_ui_send("CHECK"); return; }
 if (hit(x, y, 528, 316, 226, 58)) { (void)ota_ui_send("APPLY"); return; }
 if (hit(x, y, 766, 316, 226, 58)) { (void)ota_ui_send("SMB_APPLY"); return; }
 if (hit(x, y, 32, 388, 360, 58)) { (void)ota_ui_send("FLASH_FULL_SYSTEM"); return; }
 if (hit(x, y, 404, 388, 284, 58)) { (void)ota_ui_send("FLASH_RECOVERY"); return; }
 if (hit(x, y, 700, 388, 292, 58)) { ota_ui_request_sd_backup(); return; }
 if (hit(x, y, 32, 456, 464, 48)) { (void)ota_ui_send("REBOOT"); return; }
 if (hit(x, y, 528, 456, 464, 48)) { (void)ota_ui_send("REBOOT_RECOVERY"); return; }
}

#endif
