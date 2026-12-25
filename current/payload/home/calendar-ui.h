/* SPDX-License-Identifier: GPL-2.0-only */
/* Full-month calendar view for PD10 Nano Home (1024x600).
 * Opened by swiping left/right on the Hero Clock card or via Dock/Quick Actions. */
#ifndef NANO_CALENDAR_UI_H
#define NANO_CALENDAR_UI_H

static int calendar_screen;
static int cal_view_year = 2026, cal_view_month = 12, cal_view_day = 25;

static int calendar_dow_mon0(int y, int m, int d) {
 static const int t[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
 int yy = y - (m < 3);
 int sun0 = (yy + yy / 4 - yy / 100 + yy / 400 + t[m - 1] + d) % 7;
 return (sun0 + 6) % 7; /* 0=Pon .. 6=Niedz */
}

static const char *calendar_month_name(int m) {
 static const char *names[12] = {
  "Styczeń", "Luty", "Marzec", "Kwiecień", "Maj", "Czerwiec",
  "Lipiec", "Sierpień", "Wrzesień", "Październik", "Listopad", "Grudzień"
 };
 return (m >= 1 && m <= 12) ? names[m - 1] : "Miesiąc";
}

static const char *calendar_dow_name(int dow) {
 static const char *names[7] = {
  "Poniedziałek", "Wtorek", "Środa", "Czwartek", "Piątek", "Sobota", "Niedziela"
 };
 return (dow >= 0 && dow < 7) ? names[dow] : "";
}

static void calendar_open(time_t now) {
 struct tm t;
 if (!clock_valid(now)) now = (time_t)NANO_BUILD_EPOCH;
 if (clock_valid(now) && localtime_r(&now, &t)) {
  cal_view_year = t.tm_year + 1900;
  cal_view_month = t.tm_mon + 1;
  cal_view_day = t.tm_mday;
 } else {
  cal_view_year = 2026;
  cal_view_month = 12;
  cal_view_day = 25;
 }
 calendar_screen = 1;
}

static void calendar_step_month(int delta) {
 cal_view_month += delta;
 if (cal_view_month < 1) {
  cal_view_month = 12;
  if (cal_view_year > 2020) cal_view_year--;
 } else if (cal_view_month > 12) {
  cal_view_month = 1;
  if (cal_view_year < 2095) cal_view_year++;
 }
 int md = month_days(cal_view_year, cal_view_month);
 if (cal_view_day > md) cal_view_day = md;
}

static int calendar_has_event(int day, int month) {
 char pat1[16], pat2[16];
 snprintf(pat1, sizeof pat1, "%02d.%02d", day, month);
 if (strstr(net_agenda, pat1)) return 1;
 if (day < 10) {
  snprintf(pat2, sizeof pat2, "%d.%02d", day, month);
  if (strstr(net_agenda, pat2)) return 1;
 }
 return 0;
}

static void calendar_render(time_t now) {
 uint16_t white = rgb(235, 246, 251), muted = rgb(157, 181, 198);
 uint16_t sky = rgb(56, 189, 248), emerald = rgb(52, 211, 153);
 uint16_t amber = rgb(251, 191, 36);
 uint16_t card_fill = rgb(15, 23, 42), card_brd = rgb(148, 163, 184);

 bento_sub_bg();
 bento_fill_rr(0, 0, W, 76, 0, rgb(9, 14, 26), 192U);
 bento_hline(0, 76, W, card_brd, 48U);

 char title[48];
 snprintf(title, sizeof title, "%s %d", calendar_month_name(cal_view_month), cal_view_year);
 text_clip(28, 22, title, 2, white, 24, 12, 350, 64);

 wifi_button(360, 16, 56, 44, "<", 0, 2);
 wifi_button(424, 16, 56, 44, ">", 0, 2);
 wifi_button(492, 16, 110, 44, "DZIŚ", 0, 1);
 wifi_button(850, 16, 142, 44, "WRÓĆ", 0, 2);

 int today_y = 0, today_m = 0, today_d = 0;
 struct tm tm_now;
 if (clock_valid(now) && localtime_r(&now, &tm_now)) {
  today_y = tm_now.tm_year + 1900;
  today_m = tm_now.tm_mon + 1;
  today_d = tm_now.tm_mday;
 }

 /* Left panel: 7x6 Month Grid (x=24..648, y=88..582) */
 bento_glass(24, 88, 624, 494, 16, card_fill, 158U, card_brd, 58U);
 static const char *hdr[7] = {"PN", "WT", "ŚR", "CZ", "PT", "SB", "ND"};
 for (int c = 0; c < 7; c++) {
  int cx = 34 + c * 86;
  uint16_t hc = (c >= 5) ? amber : muted;
  text(cx + 30, 100, hdr[c], 1, hc);
 }

 int first_dow = calendar_dow_mon0(cal_view_year, cal_view_month, 1);
 int total_days = month_days(cal_view_year, cal_view_month);

 for (int cell = 0; cell < 42; cell++) {
  int d = cell - first_dow + 1;
  if (d < 1 || d > total_days) continue;
  int row = cell / 7;
  int col = cell % 7;
  int x = 34 + col * 86;
  int y = 128 + row * 73;
  int is_today = (cal_view_year == today_y && cal_view_month == today_m && d == today_d);
  int is_sel = (d == cal_view_day);
  int has_ev = calendar_has_event(d, cal_view_month);

  uint16_t fill = is_sel ? sky : is_today ? emerald : rgb(22, 34, 54);
  unsigned fa = is_sel ? 168U : is_today ? 64U : 120U;
  uint16_t brd = is_today ? emerald : is_sel ? sky : card_brd;
  unsigned ba = (is_today || is_sel) ? 210U : 36U;
  bento_glass(x, y, 80, 66, 10, fill, fa, brd, ba);

  char ds[12];
  snprintf(ds, sizeof ds, "%d", d);
  uint16_t dfg = is_sel ? rgb(255, 255, 255) : (col >= 5 && !is_today) ? amber : white;
  text(x + (d < 10 ? 30 : 20), y + 14, ds, 2, dfg);

  if (is_today)
   text_clip(x + 16, y + 46, "DZIŚ", 1, is_sel ? rgb(255, 255, 255) : emerald, x + 4, y + 42, x + 76, y + 62);
  else if (has_ev)
   bento_dot(x + 40, y + 52, 4, amber);
 }

 /* Right panel: Selected day details & Agenda (x=662..1000, y=88..582) */
 bento_glass(662, 88, 338, 494, 16, card_fill, 158U, card_brd, 58U);
 int sel_dow = calendar_dow_mon0(cal_view_year, cal_view_month, cal_view_day);
 char sel_hdr[48];
 snprintf(sel_hdr, sizeof sel_hdr, "%d %s %d", cal_view_day, calendar_month_name(cal_view_month), cal_view_year);
 text_clip(682, 106, sel_hdr, 1, sky, 678, 100, 984, 130);
 text_clip(682, 130, calendar_dow_name(sel_dow), 2, white, 678, 124, 984, 168);
 bento_hline(682, 174, 298, card_brd, 40U);

 text(682, 188, "WYDARZENIA (ICS / KALENDARZ)", 1, muted);
 text_wrap_clip(682, 214, net_agenda, 1, white, 28, 7, 680, 210, 984, 386);
 bento_hline(682, 394, 298, card_brd, 40U);

 text(682, 406, "POGODA", 1, muted);
 text_wrap_clip(682, 430, weather_view, 1, emerald, 28, 2, 680, 426, 984, 474);

 text_clip(682, 486, "Przesuń <->: zmień miesiąc", 1, muted, 678, 480, 984, 508);
 wifi_button(682, 518, 298, 46, "BUDZIK I ALARM", 0, 1);
}

static void calendar_touch(int x, int y, time_t now) {
 if (hit(x, y, 850, 16, 142, 44)) { calendar_screen = 0; return; }
 if (hit(x, y, 360, 16, 56, 44)) { calendar_step_month(-1); return; }
 if (hit(x, y, 424, 16, 56, 44)) { calendar_step_month(1); return; }
 if (hit(x, y, 492, 16, 110, 44)) { calendar_open(now); return; }
 if (hit(x, y, 682, 518, 298, 46)) { calendar_screen = 0; alarm_settings_open(); return; }

 int first_dow = calendar_dow_mon0(cal_view_year, cal_view_month, 1);
 int total_days = month_days(cal_view_year, cal_view_month);
 for (int cell = 0; cell < 42; cell++) {
  int d = cell - first_dow + 1;
  if (d < 1 || d > total_days) continue;
  int row = cell / 7, col = cell % 7;
  int cx = 34 + col * 86, cy = 128 + row * 73;
  if (hit(x, y, cx, cy, 80, 66)) { cal_view_day = d; return; }
 }
}

#endif
