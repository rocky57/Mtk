/* SPDX-License-Identifier: GPL-2.0-only */
/* Unified Settings hub for PD10 Nano Home (1024x600).
 * Centralizes Wi-Fi, SMB logs, OTA updates, SGX531 GPU test, Audio, Photos,
 * Date/Time, Touch Calibration, and UI Theme in one organized screen. */
#ifndef NANO_SETTINGS_UI_H
#define NANO_SETTINGS_UI_H

static int settings_screen;
static int settings_return;

static void settings_open(void) {
 settings_screen = 1;
 settings_return = 0;
}

static void settings_render(void) {
 uint16_t white = rgb(235, 246, 251), muted = rgb(157, 181, 198);
 uint16_t sky = rgb(56, 189, 248), emerald = rgb(52, 211, 153);
 uint16_t amber = rgb(251, 191, 36), violet = rgb(196, 181, 253);
 uint16_t card_fill = rgb(15, 23, 42), card_brd = rgb(148, 163, 184);

 bento_sub_bg();
 bento_fill_rr(0, 0, W, 76, 0, rgb(9, 14, 26), 192U);
 bento_hline(0, 76, W, card_brd, 48U);
 text_clip(28, 14, "Ustawienia systemu", 2, white, 24, 8, 436, 50);
 text_clip(28, 50, "Wi-Fi, Bluetooth, SMB, OTA, GPU, SD, audio", 1, muted, 24, 46, 436, 72);
#ifdef NANO_SD_UI_H
 wifi_button(444, 16, 190, 44, sd_ui_has_error() ? "KARTA SD: BŁĄD!" : "KARTA SD: OK", sd_ui_has_error(), 1);
#endif
 wifi_button(646, 16, 192, 44, ui_daylight ? "TRYB: DZIEŃ" : "TRYB: AURORA", 0, 1);
 wifi_button(850, 16, 142, 44, "WRÓĆ", 0, 2);

 const char *titles[9] = {
  "Wi-Fi i sieć",
  "Logi sieciowe (SMB)",
  "Aktualizacja OTA",
  "Grafika GPU (SGX531)",
  "Audio i testy dźwięku",
  "Zdjęcia i ekran",
  "Data i czas",
  "Kalibracja dotyku",
  "Bluetooth (MT6620)"
 };
 char subs[9][64];
 snprintf(subs[0], sizeof subs[0], "%s", wifi_data.state == W_IP ? (wifi_data.ssid[0] ? wifi_data.ssid : "Połączono") : wifi_state_text(wifi_data.state));
 snprintf(subs[1], sizeof subs[1], "%.50s", smb_live_status);
 snprintf(subs[2], sizeof subs[2], "Wersja: %s • GitHub", runtime_revision);
 snprintf(subs[3], sizeof subs[3], "%s", sgx_active ? "SGX531 DPI aktywne" : sgx_wall_visible ? "SGX531 tło aktywne" : "RenderD128 / Test 3D");
 snprintf(subs[4], sizeof subs[4], "%.50s", audio_test_status);
 snprintf(subs[5], sizeof subs[5], "Tryb: %s • %s", photo_mode_name(), have_photo ? "Zdjęcie OK" : "Brak zdjęcia");
 snprintf(subs[6], sizeof subs[6], "%.50s", clock_source);
 snprintf(subs[7], sizeof subs[7], "%s", cal_active ? "Skalibrowany (SD)" : "Domyślny profil PD10");
 snprintf(subs[8], sizeof subs[8], "%.50s", bt_data.status[0] ? bt_data.status : "Skanuj urządzenia (hci0)");

 uint16_t accents[9] = {sky, emerald, sky, emerald, violet, amber, sky, violet, amber};

 for (int i = 0; i < 9; i++) {
  int row = i / 3, col = i % 3;
  int x = 24 + col * 330;
  int y = 92 + row * 158;
  bento_glass(x, y, 316, 144, 16, card_fill, 164U, accents[i], 76U);
  bento_fill_rr(x + 18, y + 2, 72, 4, 2, accents[i], 235U);
  text_clip(x + 18, y + 22, titles[i], 1, white, x + 12, y + 14, x + 304, y + 50);
  text_wrap_clip(x + 18, y + 58, subs[i], 1, muted, 28, 2, x + 14, y + 54, x + 304, y + 104);
  text_clip(x + 18, y + 112, "Otwórz ->", 1, accents[i], x + 14, y + 108, x + 304, y + 136);
 }

 text_clip(24, 572, "PD10 TabletOS • Wszystkie ustawienia w jednym miejscu", 1, muted, 20, 566, 990, 594);
}

static void settings_touch(int x, int y, time_t now) {
 if (hit(x, y, 850, 16, 142, 44)) { settings_screen = 0; settings_return = 0; return; }
 if (hit(x, y, 646, 16, 192, 44)) { ui_daylight = !ui_daylight; return; }
#ifdef NANO_SD_UI_H
 if (hit(x, y, 444, 16, 190, 44)) { settings_screen = 0; settings_return = 1; sd_ui_open(); return; }
#endif
 for (int i = 0; i < 9; i++) {
  int row = i / 3, col = i % 3;
  int bx = 24 + col * 330, by = 92 + row * 158;
  if (!hit(x, y, bx, by, 316, 144)) continue;
  settings_screen = 0;
  settings_return = 1;
  if (i == 0) { wifi_screen = 1; wifi_page = 0; wifi_hint[0] = 0; wifi_start(W_SCAN, NULL); }
  else if (i == 1) { smb_log_open(); }
  else if (i == 2) { ota_ui_open(); }
  else if (i == 3) { sgx_ui_open(); }
  else if (i == 4) { audio_settings_screen = 1; }
  else if (i == 5) { photo_settings_screen = 1; }
  else if (i == 6) { clock_open(now); }
  else if (i == 7) { cal_open(); }
  else if (i == 8) { bt_ui_open(); }
  return;
 }
}

#endif
