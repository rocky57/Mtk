#!/usr/bin/env python3
"""Host behavioral regression tests for reorganized Bento UI, pull-down topbar,
animated character, full-month calendar, unified settings, and swipe gestures."""
import os
import shlex
import subprocess
import tempfile
from pathlib import Path

P = Path(__file__).resolve().parent
src_text = (P / 'nano-home.c').read_text()
start = src_text.index('enum glyph_mark')
end = src_text.index('static int text_cols')
text_snippet = src_text[start:end]
text_end = src_text.index('static int text_wrap_clip')
ui_helpers_end = src_text.index('static uint16_t blend565(uint16_t s,uint16_t d,unsigned a){')
text_full = src_text[start:ui_helpers_end]

# Extract bento glass/draw helpers (from bento_in_rr or bento-theme.h if present)
bento_theme = (P / 'bento-theme.h').read_text()

HARNESS = f"""
#include <assert.h>
#include <ctype.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define W 1024
#define H 600
#define NANO_HOST_TEST 1
#define NANO_BUILD_EPOCH 1798156800
#define PD10_RECT_MAX 32U

/* Minimal input_event mock for touch-filter.h on non-Linux hosts */
#ifndef EV_ABS
#define EV_SYN 0x00
#define EV_ABS 0x03
#define SYN_REPORT 0
#define SYN_DROPPED 3
#define ABS_MT_SLOT 0x2f
#define ABS_MT_POSITION_X 0x35
#define ABS_MT_POSITION_Y 0x36
#define ABS_MT_TRACKING_ID 0x39
struct input_event {{
 long long input_event_sec;
 long long input_event_usec;
 unsigned short type;
 unsigned short code;
 int value;
}};
struct input_absinfo {{ int value; }};
#define EVIOCGABS(x) 0
#define EVIOCGMTSLOTS(x) 0
static int mock_ioctl(int fd, unsigned long req, ...) {{ (void)fd; (void)req; return -1; }}
#define ioctl mock_ioctl
#endif

static uint16_t pixels[W * H];
static uint16_t photo[W * H];
static int touch_fd = -1, last_x, last_y;
static int have_photo = 0, ui_daylight = 0, sgx_wall_visible = 0, sgx_active = 0;
static unsigned sgx_count = 0;
static int cal_screen = 0, clock_screen = 0, cal_active = 0;
static int audio_settings_screen = 0, photo_settings_screen = 0, music_screen = 0;
static int wifi_screen = 0, wifi_page = 0;
static char wifi_hint[80];
static int smb_log_screen = 0, ota_screen = 0, sgx_screen = 0, alarm_settings_screen = 0;

static char net_alarm[64] = "";
static char net_agenda[256] = "25.12 10:00 Spotkanie świąteczne\\n05.12 14:00 Test PD10";
static char weather_view[96] = "2.5°C Pogodnie";
static int weather_code = 1;
static char sd_label[64] = "CARD OK";
static char usb_label[64] = "CHG";
static char photo_label[64] = "Brak zdjęcia";
static char music_status[64] = "PLAY: Demo Track";
static char runtime_revision[32] = "v32.6";
static char clock_source[80] = "MANUAL / OK";
static char smb_live_status[256] = "SMB IDLE";
static char audio_test_status[128] = "Audio ready";
static int clock_estimated = 0, calendar_lines = 0;

static struct {{ int mv, pct, external, present; }} battery = {{ 4120, 92, 1, 1 }};
enum {{ W_NO_DEVICE, W_NO_SERVICE, W_SCAN, W_STATUS, W_CONNECT, W_DISCONNECT, W_IP, W_LINK }};
static struct {{ int state; char ssid[33]; }} wifi_data = {{ W_IP, "HomeNet" }};
static const char *wifi_state_text(int s) {{ return s == W_IP ? "Połączono" : "Rozłączono"; }}
static int wifi_start(int op, const void *arg) {{ (void)op; (void)arg; return 1; }}

static uint16_t rgb(unsigned r, unsigned g, unsigned b) {{
 return (uint16_t)(((r & 0xf8U) << 8) | ((g & 0xfcU) << 3) | (b >> 3));
}}
static uint16_t blend565(uint16_t fg, uint16_t bg, unsigned a) {{
 unsigned fr = fg >> 11, fg_ = (fg >> 5) & 63, fb = fg & 31;
 unsigned br = bg >> 11, bg_ = (bg >> 5) & 63, bb = bg & 31;
 unsigned r = (fr * a + br * (255U - a)) / 255U;
 unsigned g = (fg_ * a + bg_ * (255U - a)) / 255U;
 unsigned b = (fb * a + bb * (255U - a)) / 255U;
 return (uint16_t)((r << 11) | (g << 5) | b);
}}
static unsigned utf8_next(const char **p) {{
 const unsigned char *s = (const unsigned char *)*p;
 unsigned c = *s++;
 if (c < 0x80) {{ *p = (const char *)s; return c; }}
 if ((c & 0xe0) == 0xc0 && s[0]) {{ unsigned v = ((c & 0x1f) << 6) | (s[0] & 0x3f); *p = (const char *)(s + 1); return v; }}
 if ((c & 0xf0) == 0xe0 && s[0] && s[1]) {{ unsigned v = ((c & 0x0f) << 12) | ((s[0] & 0x3f) << 6) | (s[1] & 0x3f); *p = (const char *)(s + 2); return v; }}
 *p = (const char *)s; return 0x3f;
}}
#include "glyphs.h"
{text_full}

static void rect(int x, int y, int w, int h, uint16_t c) {{
 for (int j = 0; j < h; j++) for (int i = 0; i < w; i++)
  if (x + i >= 0 && x + i < W && y + j >= 0 && y + j < H) pixels[(y + j) * W + x + i] = c;
}}
static void ui_scale(uint16_t *dst, int dst_w, int dw, int dh, const uint16_t *src, int sw, int sh) {{
 (void)dst; (void)dst_w; (void)dw; (void)dh; (void)src; (void)sw; (void)sh;
}}
static int hit(int x, int y, int bx, int by, int bw, int bh) {{
 return x >= bx && x < bx + bw && y >= by && y < by + bh;
}}
static void wifi_button(int x, int y, int w, int h, const char *label, int active, int scale) {{
 (void)scale;
 rect(x, y, w, h, active ? rgb(14, 165, 233) : rgb(15, 23, 42));
 text_clip(x + 8, y + 8, label, 1, rgb(255, 255, 255), x, y, x + w, y + h);
}}
static void sgx_accent(int x, int y, int w, int h, uint16_t c) {{ rect(x, y, w, h, c); }}
static int sgx_digits(const char *s, int n, uint16_t c) {{ (void)s; (void)n; (void)c; return 0; }}
static int sgx_wall(void) {{ return 0; }}
static int clock_valid(time_t now) {{ struct tm t; return localtime_r(&now, &t) && t.tm_year >= 120; }}
static int month_days(int y, int m) {{
 static const int d[] = {{31,28,31,30,31,30,31,31,30,31,30,31}};
 return m >= 1 && m <= 12 ? d[m - 1] + (m == 2 && y % 4 == 0 && (y % 100 != 0 || y % 400 == 0)) : 0;
}}
static const char *photo_mode_name(void) {{ return "AUTO"; }}
static int alarm_home_active(void) {{ return 1; }}
static int alarm_home_badge(char *out, size_t cap, int snoozed) {{
 snprintf(out, cap, "%s", snoozed ? "BUDZIK 06:30 (DRZEMKA)" : "BUDZIK 06:30 (PN-PT)");
 return 1;
}}

/* Stubs for screen openers */
static void music_open(void) {{ music_screen = 1; }}
static void clock_open(time_t now) {{ (void)now; clock_screen = 1; }}
static void cal_open(void) {{ cal_screen = 1; }}
static void sgx_ui_open(void) {{ sgx_screen = 1; }}
static void alarm_settings_open(void) {{ alarm_settings_screen = 1; }}
static void smb_log_open(void) {{ smb_log_screen = 1; }}
static void ota_ui_open(void) {{ ota_screen = 1; }}
static int bt_screen = 0;
static struct {{ char status[96]; }} bt_data = {{ "Gotowy" }};
static void bt_ui_open(void) {{ bt_screen = 1; }}

#include "bento-theme.h"
#include "touch-filter.h"
#include "calendar-ui.h"
#include "settings-ui.h"
#include "bento-ui.h"

int main(void) {{
 setenv("TZ", "UTC0", 1); tzset();
 /* 1. Touch filter + swipe detection */
 assert(touch_action() == 0);
 assert(tf_test() == 0);

 /* 2. Full month calendar math & interaction */
 assert(calendar_dow_mon0(2026, 12, 25) == 4); /* Friday */
 assert(calendar_has_event(25, 12) == 1);
 assert(calendar_has_event(5, 12) == 1);
 assert(calendar_has_event(15, 12) == 0);
 time_t now = 1798196400; /* 2026-12-25 11:00:00 UTC */
 calendar_open(now);
 assert(calendar_screen == 1 && cal_view_year == 2026 && cal_view_month == 12 && cal_view_day == 25);
 calendar_step_month(1);
 assert(cal_view_year == 2027 && cal_view_month == 1);
 calendar_step_month(-1);
 assert(cal_view_year == 2026 && cal_view_month == 12);
 calendar_render(now);
 /* Tap on Budzik button inside calendar */
 calendar_touch(700, 530, now);
 assert(!calendar_screen && alarm_settings_screen);
 alarm_settings_screen = 0;

 /* 3. Unified Settings hub */
 settings_open();
 assert(settings_screen == 1);
 settings_render();
 /* Tap Wi-Fi card (0) -> sets settings_return=1 and opens wifi_screen */
 settings_touch(100, 150, now);
 assert(!settings_screen && settings_return == 1 && wifi_screen == 1);
 wifi_screen = 0; settings_return = 0;
 /* Tap Theme toggle button in header -> toggles ui_daylight without leaving settings */
 settings_open();
 int prev_day = ui_daylight;
 settings_touch(700, 30, now);
 assert(settings_screen == 1 && ui_daylight == !prev_day);
 /* Tap Bluetooth card (8) -> sets settings_return=1 and opens bt_screen */
 settings_touch(750, 450, now);
 assert(!settings_screen && settings_return == 1 && bt_screen == 1);
 bt_screen = 0; settings_return = 0;
 settings_open();
 settings_touch(900, 30, now);
 assert(!settings_screen);

 /* 4. Bento Home: clock click -> Budzik, topbar pull-down, animated character */
 ui_daylight = 0;
 bento_render_home(now, 0, 1);
 /* Verify animated character drew pixels in Buddy tile and redraw helper works */
 int buddy_lit = 0;
 for (int y = BENTO_ROW2_Y + 60; y < BENTO_ROW2_Y + 170; y++)
  for (int x = BENTO_RIGHT_X + 60; x < BENTO_RIGHT_X + 220; x++)
   if (pixels[y * W + x] != rgb(7, 13, 26)) buddy_lit++;
 assert(buddy_lit > 200);
 assert(bento_anim_redraw(0, 1) == 1);

 /* Click on Hero Clock (page 0) -> opens Budzik */
 alarm_settings_screen = 0;
 bento_touch_home(BENTO_LEFT_X + 100, BENTO_ROW1_Y + 120, 0, now);
 assert(alarm_settings_screen == 1);
 alarm_settings_screen = 0;

 /* A delayed redraw advances to the wall-clock phase. Covering Buddy pauses it. */
 bento_cube_phase = 0;
 assert(bento_buddy_tick(1000, 1) && bento_cube_phase == 1);
 assert(!bento_buddy_tick(1074, 1));
 assert(bento_buddy_tick(1226, 1) && bento_cube_phase == 4);
 assert(!bento_buddy_tick(9999, 0) && bento_cube_phase == 4);
 assert(bento_buddy_tick(20000, 1) && bento_cube_phase == 5);
 bento_cube_phase = 0;
 bento_buddy_tick(0, 0);
 assert(bento_shade_move(BENTO_TOP_SHADE_H + 20) && topbar_anim_h == BENTO_TOP_SHADE_H);
 assert(bento_shade_move(0) && topbar_drag_y == 1 && topbar_anim_h == 1);
 bento_topbar_set_open(0);
 topbar_anim_h = 0;
 /* 5. Smooth Hero Clock <-> Mini-Calendar carousel + Hero-only dirty-rect cache */
 assert(hero_page == 0 && hero_slide_x == 0);
 bento_hero_set_page(1);
 assert(bento_ui_animating() == 1);
 int stepped = 0;
 uint64_t t_ms = 100;
 while (bento_ui_animating() && stepped < 40) {{
  bento_ui_tick(t_ms);
  if (stepped == 0) assert(hero_slide_x < 0 && hero_slide_x > -BENTO_LEFT_W);
  bento_render_home(now, 0, 1);
  if (stepped == 0) assert(ui_dirty_x0 == BENTO_LEFT_X && ui_dirty_y0 == BENTO_ROW1_Y &&
                           ui_dirty_x1 == BENTO_LEFT_X + BENTO_LEFT_W && ui_dirty_y1 == BENTO_ROW1_Y + BENTO_HERO_H);
  t_ms += 25;
  stepped++;
 }}
 assert(stepped > 1 && hero_slide_x == -BENTO_LEFT_W && !bento_ui_animating());
 /* Mini-Calendar month arrow > steps to 2027-01 */
 bento_touch_home(BENTO_LEFT_X + 365, BENTO_ROW1_Y + 28, 0, now);
 assert(cal_view_year == 2027 && cal_view_month == 1);
 /* Mini-Calendar month arrow < steps back to 2026-12 */
 bento_touch_home(BENTO_LEFT_X + 325, BENTO_ROW1_Y + 28, 0, now);
 assert(cal_view_year == 2026 && cal_view_month == 12);
 /* Tap a day cell in mini-calendar -> selects day & opens full-screen calendar */
 bento_touch_home(BENTO_LEFT_X + 18 + 3 * 53 + 20, BENTO_ROW1_Y + 82 + 10, 0, now);
 assert(calendar_screen == 1 && cal_view_year == 2026 && cal_view_month == 12 && cal_view_day == 3);
 calendar_screen = 0;
 /* Multi-event calendar file loader & full-screen render */
 {{
  const char *evp = "/tmp/pd10-test-cal-all.txt";
  FILE *ef = fopen(evp, "w");
  assert(ef != NULL);
  fputs("2026-12-03|09:00|Spotkanie A\\n2026-12-18|ALL DAY|Wydarzenie B\\n2026-12-25|10:00|Święta\\n", ef);
  fclose(ef);
  assert(calendar_load_events_from(evp) == 1);
  assert(cal_event_count == 3);
  assert(calendar_has_event(3, 12) == 1 && calendar_has_event(18, 12) == 1 && calendar_has_event(19, 12) == 0);
  calendar_render(now);
  unlink(evp);
  cal_event_count = 0;
 }}
 /* Tap "Pełny ->" opens full-screen calendar */
 bento_touch_home(BENTO_LEFT_X + 320, BENTO_ROW1_Y + 310, 0, now);
 assert(calendar_screen == 1);
 calendar_screen = 0;
 /* Tap bottom carousel dot bar switches back smoothly to Hero Clock */
 bento_touch_home(BENTO_LEFT_X + 100, BENTO_ROW1_Y + BENTO_HERO_H - 16, 0, now);
 assert(hero_page == 0 && bento_ui_animating());
 while (bento_ui_animating()) {{ bento_ui_tick(t_ms); t_ms += 25; }}
 assert(hero_slide_x == 0);

 /* 6. Smooth Top Bar pull-down shade animation */
 assert(!topbar_open && topbar_anim_h == 0);
 bento_touch_home(600, 20, 0, now);
 assert(topbar_open == 1 && bento_ui_animating());
 stepped = 0;
 while (bento_ui_animating() && stepped < 40) {{
  bento_ui_tick(t_ms);
  if (stepped == 0) assert(topbar_anim_h > 0 && topbar_anim_h < BENTO_TOP_SHADE_H);
  bento_render_home(now, 0, 1);
  t_ms += 25;
  stepped++;
 }}
 assert(stepped > 1 && topbar_anim_h == BENTO_TOP_SHADE_H && !bento_ui_animating());
 /* Tap "Test GPU ->" inside pull-down shade -> smoothly closes shade & opens SGX */
 sgx_screen = 0;
 bento_touch_home(420, 250, 0, now);
 assert(!topbar_open && sgx_screen == 1 && bento_ui_animating());
 while (bento_ui_animating()) {{ bento_ui_tick(t_ms); t_ms += 25; }}
 assert(topbar_anim_h == 0);
 sgx_screen = 0;

 /* Dock: Kalendarz (idx 3) and Ustawienia (idx 5) */
 bento_touch_home(BENTO_DOCK_X0 + 3 * (BENTO_DOCK_BTN_W + BENTO_DOCK_GAP) + 20, BENTO_DOCK_BTN_Y + 15, 0, now);
 assert(calendar_screen == 1);
 calendar_screen = 0;
 bento_touch_home(BENTO_DOCK_X0 + 5 * (BENTO_DOCK_BTN_W + BENTO_DOCK_GAP) + 20, BENTO_DOCK_BTN_Y + 15, 0, now);
 assert(settings_screen == 1);
 settings_screen = 0;

 /* 7. Smooth 60 FPS desktop swipe transition (both directions, zero per-frame widget re-render) */
 for (int i = 0; i < W * H; i++) pixels[i] = 0x1111;
 bento_desktop_start_slide(1);
 assert(desktop_slide_active == 1 && desktop_slide_x == W && bento_ui_animating() == 1);
 for (int i = 0; i < W * H; i++) desktop_next_frame[i] = 0x2222;
 desktop_slide_have_frames = 1;
 stepped = 0;
 while (desktop_slide_active && stepped < 40) {{
  bento_ui_tick(t_ms);
  if (stepped == 0) {{
   assert(desktop_slide_x > 0 && desktop_slide_x < W);
   bento_desktop_composite_slide();
   assert(pixels[10 * W + 0] == 0x1111 && pixels[10 * W + W - 1] == 0x2222);
  }}
  t_ms += 16;
  stepped++;
 }}
 assert(stepped > 1 && !desktop_slide_active && desktop_slide_x == 0);
 /* Reverse swipe (dir = -1) */
 for (int i = 0; i < W * H; i++) pixels[i] = 0x3333;
 bento_desktop_start_slide(-1);
 for (int i = 0; i < W * H; i++) desktop_next_frame[i] = 0x4444;
 desktop_slide_have_frames = 1;
 bento_ui_tick(t_ms);
 assert(desktop_slide_x < 0 && desktop_slide_x > -W);
 bento_desktop_composite_slide();
 assert(pixels[10 * W + 0] == 0x4444 && pixels[10 * W + W - 1] == 0x3333);
 while (desktop_slide_active) {{ bento_ui_tick(t_ms); t_ms += 16; }}
 assert(!desktop_slide_active && desktop_slide_x == 0);

 puts("PASS: Bento reorg (swipe, animated shade, mini-calendar carousel, month calendar, unified settings, animated buddy, clock->alarm, 60fps desktop slide)");
 return 0;
}}
"""

for cc_name in ('gcc', 'clang'):
 cc = shlex.split(os.environ.get('CC', cc_name))
 with tempfile.TemporaryDirectory() as td:
  c = Path(td) / 'bento_reorg.c'
  exe = Path(td) / 'bento_reorg'
  c.write_text(HARNESS)
  subprocess.run(
   [*cc, '-std=gnu11', '-O2', '-Wall', '-Wextra', '-Werror', '-Wno-misleading-indentation', '-I', str(P), str(c), '-o', str(exe)],
   check=True,
  )
  subprocess.run([str(exe)], check=True)
