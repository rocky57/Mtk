/* SPDX-License-Identifier: GPL-2.0-only */
/* Generic PD10 multimedia parent player UI for nano-home.
 * Shared fullscreen video/camera player for ALL apps (YouTube, Home Assistant,
 * future intercom/LAN video). Reads zero-conversion PD56 1024x600 RGB565 frames
 * from /run/pd10/media-frame.raw and publishes directly to GPU display list. */
#ifndef PD10_MEDIA_PLAYER_UI_H
#define PD10_MEDIA_PLAYER_UI_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <time.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/stat.h>
#ifndef O_NOFOLLOW
#define O_NOFOLLOW 0
#endif

#define MP_FRAME_MAGIC 0x36354450U /* "PD56" */
#define MP_FRAME_FLAG_HW_MDP (1U << 0)
#define MP_FRAME_FLAG_LIVE   (1U << 1)

struct mp_frame_hdr {
 uint32_t magic;
 uint32_t seq;
 uint32_t width;
 uint32_t height;
 uint32_t x0;
 uint32_t y0;
 uint32_t dw;
 uint32_t dh;
 uint32_t flags;
 uint32_t reserved[7];
};

static int mp_active = 0;
static int mp_hud_visible = 1;
static uint64_t mp_hud_hide_ms = 0ULL;
static char mp_owner[32] = "";
static char mp_kind[16] = "video";
static char mp_title[160] = "";
static char mp_state[24] = "IDLE";
static char mp_backend[16] = "CPU";
static char mp_codec[24] = "";
static char mp_msg[192] = "";
static unsigned mp_fps = 0U;
static int mp_pos_s = 0;
static int mp_dur_s = 0;
static int mp_have_frame = 0;
static uint32_t mp_last_seq = 0U;
static uint32_t mp_gpu_gen = 0U;
static uint16_t mp_frame_buf[2][W * H];
static unsigned mp_frame_front;
static int mp_map_fd = -1;
static const struct mp_frame_hdr *mp_map_hdr = NULL;
static time_t mp_state_mt = 0;
static ino_t mp_state_ino = 0;
static uint64_t mp_next_poll_ms = 0ULL;

/* Shared HUD button geometry (used identically by render and hit-test). */
struct mp_btn_rect { int x, y, w, h; };
static const struct mp_btn_rect mp_btn_back   = { 16,  12, 134, 38 };
static const struct mp_btn_rect mp_btn_home   = { 854, 12, 154, 38 };
static const struct mp_btn_rect mp_btn_rwd    = { 242, 536, 112, 44 };
static const struct mp_btn_rect mp_btn_toggle = { 370, 536, 168, 44 };
static const struct mp_btn_rect mp_btn_fwd    = { 554, 536, 112, 44 };
static const struct mp_btn_rect mp_btn_stop   = { 682, 536, 112, 44 };
static const struct mp_btn_rect mp_bar_seek   = { 36,  500, 952, 24 };

static int mp_rect_hit(struct mp_btn_rect r, int x, int y)
{
 return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

static void mp_send_request(const char *cmd)
{
 FILE *f = fopen("/run/pd10/media-request.tmp", "wb");
 if (!f) return;
 fprintf(f, "%s\n", cmd);
 if (fclose(f) == 0) rename("/run/pd10/media-request.tmp", "/run/pd10/media-request.txt");
 else unlink("/run/pd10/media-request.tmp");
}

static void mp_unmap_frame(void)
{
 if (mp_map_hdr) {
  munmap((void *)(uintptr_t)mp_map_hdr, sizeof(*mp_map_hdr) + (size_t)W * H * 2U);
  mp_map_hdr = NULL;
 }
 if (mp_map_fd >= 0) {
  close(mp_map_fd);
  mp_map_fd = -1;
 }
}

static __attribute__((unused)) uint64_t mp_now_ms(void)
{
 struct timespec ts;
 if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0ULL;
 return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)ts.tv_nsec / 1000000ULL;
}

static int mp_ensure_map(void)
{
 if (mp_map_hdr) return 1;
#ifdef O_CLOEXEC
 int fd = open("/run/pd10/media-frame.raw", O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
#else
 int fd = open("/run/pd10/media-frame.raw", O_RDONLY | O_NOFOLLOW);
#endif
 if (fd < 0) return 0;
 struct stat st;
 size_t need = sizeof(*mp_map_hdr) + (size_t)W * H * 2U;
 if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || (size_t)st.st_size < need) {
  close(fd);
  return 0;
 }
 void *m = mmap(NULL, need, PROT_READ, MAP_SHARED, fd, 0);
 if (m == MAP_FAILED) { close(fd); return 0; }
 mp_map_fd = fd;
 mp_map_hdr = (const struct mp_frame_hdr *)m;
 return 1;
}

static void media_player_open(const char *owner, const char *kind, const char *title, uint64_t now_ms)
{
 mp_active = 1;
 mp_hud_visible = 1;
 mp_hud_hide_ms = now_ms + 4500ULL;
 snprintf(mp_owner, sizeof mp_owner, "%.31s", owner ? owner : "media");
 snprintf(mp_kind, sizeof mp_kind, "%.15s", kind ? kind : "video");
 snprintf(mp_title, sizeof mp_title, "%.159s", title ? title : "");
 snprintf(mp_state, sizeof mp_state, "BUFFERING");
 snprintf(mp_msg, sizeof mp_msg, "Łączenie ze strumieniem...");
 mp_fps = 0U;
 mp_pos_s = 0;
 mp_dur_s = 0;
 mp_have_frame = 0;
 mp_last_seq = 0U;
 mp_unmap_frame();
}

static __attribute__((unused)) void media_player_open_now(const char *owner, const char *kind, const char *title)
{
 media_player_open(owner, kind, title, mp_now_ms());
}

static void media_player_close(int stop_stream)
{
 mp_active = 0;
 mp_have_frame = 0;
 mp_unmap_frame();
 if (stop_stream) mp_send_request("stop");
}

static int mp_poll_state(void)
{
 struct stat st;
 if (stat("/run/pd10/media-state.txt", &st) != 0) return 0;
 if (st.st_ino == mp_state_ino && st.st_mtime == mp_state_mt) return 0;
 FILE *f = fopen("/run/pd10/media-state.txt", "rb");
 if (!f) return 0;
 char line[256];
 while (fgets(line, sizeof line, f)) {
  size_t n = strlen(line);
  while (n && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = 0;
  if (!strncmp(line, "STATE=", 6)) snprintf(mp_state, sizeof mp_state, "%.23s", line + 6);
  else if (!strncmp(line, "OWNER=", 6)) snprintf(mp_owner, sizeof mp_owner, "%.31s", line + 6);
  else if (!strncmp(line, "KIND=", 5)) snprintf(mp_kind, sizeof mp_kind, "%.15s", line + 5);
  else if (!strncmp(line, "TITLE=", 6) && line[6]) snprintf(mp_title, sizeof mp_title, "%.159s", line + 6);
  else if (!strncmp(line, "BACKEND=", 8)) snprintf(mp_backend, sizeof mp_backend, "%.15s", line + 8);
  else if (!strncmp(line, "CODEC=", 6)) snprintf(mp_codec, sizeof mp_codec, "%.23s", line + 6);
  else if (!strncmp(line, "FPS=", 4)) mp_fps = (unsigned)atoi(line + 4);
  else if (!strncmp(line, "POS_S=", 6)) mp_pos_s = atoi(line + 6);
  else if (!strncmp(line, "DUR_S=", 6)) mp_dur_s = atoi(line + 6);
  else if (!strncmp(line, "MSG=", 4)) snprintf(mp_msg, sizeof mp_msg, "%.191s", line + 4);
 }
 fclose(f);
 mp_state_ino = st.st_ino;
 mp_state_mt = st.st_mtime;
 return 1;
}

static int mp_poll_frame(void)
{
 if (!mp_ensure_map()) return 0;
 uint32_t s1 = mp_map_hdr->seq;
 __sync_synchronize();
 if (mp_map_hdr->magic != MP_FRAME_MAGIC || (s1 & 1U) != 0U || s1 == 0U || s1 == mp_last_seq)
  return 0;
 if (mp_map_hdr->width != (uint32_t)W || mp_map_hdr->height != (uint32_t)H)
  return 0;
 const uint16_t *src = (const uint16_t *)((const uint8_t *)mp_map_hdr + sizeof(*mp_map_hdr));
 unsigned back = mp_frame_front ^ 1U;
 memcpy(mp_frame_buf[back], src, sizeof mp_frame_buf[back]);
 uint32_t flags = mp_map_hdr->flags;
 __sync_synchronize();
 uint32_t s2 = mp_map_hdr->seq;
 if (s1 != s2) return 0; /* keep the last complete frame on screen */
 mp_frame_front = back;
 mp_last_seq = s1;
 mp_have_frame = 1;
 mp_gpu_gen++;
 if (!mp_gpu_gen) mp_gpu_gen = 1U;
 if (flags & MP_FRAME_FLAG_HW_MDP)
  snprintf(mp_backend, sizeof mp_backend, "MDP_HW");
 return 1;
}

static int media_player_tick(uint64_t now_ms, int alarm_ringing)
{
 if (!mp_active) return 0;
 if (alarm_ringing) {
  media_player_close(1);
  return 1;
 }
 int ch = 0;
 if (mp_hud_visible && mp_have_frame && !strcmp(mp_state, "PLAYING") &&
     mp_hud_hide_ms && now_ms >= mp_hud_hide_ms) {
  mp_hud_visible = 0;
  ch = 1;
 }
 if (now_ms >= mp_next_poll_ms) {
  mp_next_poll_ms = now_ms + 33ULL;
  ch |= mp_poll_frame();
  ch |= mp_poll_state();
 }
 return ch;
}

static void mp_fmt_mmss(int secs, char *out, size_t cap)
{
 if (secs < 0) secs = 0;
 int m = secs / 60, s = secs % 60;
 snprintf(out, cap, "%02d:%02d", m, s);
}

static void media_player_render(void)
{
 uint16_t white = rgb(246, 248, 252), muted = rgb(168, 176, 192), dark = rgb(12, 14, 20);
 uint16_t crimson = rgb(229, 9, 20), mint = rgb(52, 211, 153), sky = rgb(56, 189, 248);
 int is_live = (!strcmp(mp_kind, "mjpeg") || mp_dur_s <= 0);
 int is_paused = (!strcmp(mp_state, "PAUSED"));
 int is_err = (!strcmp(mp_state, "ERROR"));

 if (mp_have_frame) {
#ifdef PD10_GPU_DL_H
  if (gpu_dl_active()) {
   gpu_dl_publish_image(GPU_IMG_HA_CAM, W, H, mp_frame_buf[mp_frame_front], mp_gpu_gen);
   gpu_dl_image_clip(GPU_IMG_HA_CAM, 0, 0, W, H, 0, 0xffffffffU, 0, 0, W, H);
  } else
#endif
  {
   memcpy(pixels, mp_frame_buf[mp_frame_front], sizeof mp_frame_buf[mp_frame_front]);
  }
 } else {
  rect(0, 0, W, H, rgb(8, 10, 16));
  bento_fill_rr(232, 224, 560, 148, 18, rgb(18, 22, 34), 240U);
  bento_stroke_rr(232, 224, 560, 148, 18, is_err ? crimson : sky, 120U);
  text_wrap_clip(264, 254, mp_title[0] ? mp_title : "Odtwarzacz PD10", 2, white, 34, 1,
                 252, 246, 772, 294);
  text_wrap_clip(264, 308, mp_msg[0] ? mp_msg : "Buforowanie strumienia...", 1,
                 is_err ? crimson : muted, 52, 2, 252, 302, 772, 356);
 }

 if (!mp_hud_visible && mp_have_frame && !is_err) return;

 /* Translucent top HUD bar */
 bento_fill_rr(0, 0, W, 62, 0, rgb(8, 10, 16), 215U);
 bento_fill_rr(mp_btn_back.x, mp_btn_back.y, mp_btn_back.w, mp_btn_back.h, 19, rgb(26, 29, 42), 245U);
 bento_stroke_rr(mp_btn_back.x, mp_btn_back.y, mp_btn_back.w, mp_btn_back.h, 19, rgb(255, 255, 255), 50U);
 text(mp_btn_back.x + 22, mp_btn_back.y + 10, "← WRÓĆ", 1, white);

 bento_fill_rr(mp_btn_home.x, mp_btn_home.y, mp_btn_home.w, mp_btn_home.h, 19, rgb(26, 29, 42), 245U);
 bento_stroke_rr(mp_btn_home.x, mp_btn_home.y, mp_btn_home.w, mp_btn_home.h, 19, rgb(255, 255, 255), 50U);
 text(mp_btn_home.x + 24, mp_btn_home.y + 10, "PULPIT →", 1, white);

 char badge[64];
 if (!strcmp(mp_backend, "MDP_HW"))
  snprintf(badge, sizeof badge, "MDP HW • %u FPS", mp_fps);
 else
  snprintf(badge, sizeof badge, "%s • %u FPS", mp_backend, mp_fps);
 bento_fill_rr(678, 14, 164, 34, 17, !strcmp(mp_backend, "MDP_HW") ? rgb(14, 48, 40) : rgb(30, 32, 46), 245U);
 bento_dot(694, 31, 4, !strcmp(mp_backend, "MDP_HW") ? mint : sky);
 text_wrap_clip(706, 22, badge, 1, !strcmp(mp_backend, "MDP_HW") ? mint : muted, 16, 1, 704, 18, 836, 44);

 text_wrap_clip(166, 18, mp_title[0] ? mp_title : mp_owner, 2, white, 34, 1, 164, 12, 666, 52);

 /* Translucent bottom HUD bar */
 bento_fill_rr(0, 486, W, 114, 0, rgb(8, 10, 16), 215U);
 if (!is_live && mp_dur_s > 0) {
  int pct = (mp_pos_s * 100) / mp_dur_s;
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;
  bento_fill_rr(mp_bar_seek.x, mp_bar_seek.y + 8, mp_bar_seek.w, 8, 4, rgb(44, 48, 62), 255U);
  int fw = (mp_bar_seek.w * pct) / 100;
  if (fw > 4) bento_fill_rr(mp_bar_seek.x, mp_bar_seek.y + 8, fw, 8, 4, crimson, 255U);
  char t_cur[16], t_dur[16], t_lbl[40];
  mp_fmt_mmss(mp_pos_s, t_cur, sizeof t_cur);
  mp_fmt_mmss(mp_dur_s, t_dur, sizeof t_dur);
  snprintf(t_lbl, sizeof t_lbl, "%s / %s", t_cur, t_dur);
  text(36, 548, t_lbl, 1, muted);

  bento_fill_rr(mp_btn_rwd.x, mp_btn_rwd.y, mp_btn_rwd.w, mp_btn_rwd.h, 12, rgb(32, 36, 50), 245U);
  text(mp_btn_rwd.x + 28, mp_btn_rwd.y + 13, "-10 s", 1, white);

  bento_fill_rr(mp_btn_toggle.x, mp_btn_toggle.y, mp_btn_toggle.w, mp_btn_toggle.h, 12, white, 255U);
  text(mp_btn_toggle.x + (is_paused ? 46 : 48), mp_btn_toggle.y + 13, is_paused ? "WZNÓW" : "PAUZA", 1, dark);

  bento_fill_rr(mp_btn_fwd.x, mp_btn_fwd.y, mp_btn_fwd.w, mp_btn_fwd.h, 12, rgb(32, 36, 50), 245U);
  text(mp_btn_fwd.x + 26, mp_btn_fwd.y + 13, "+10 s", 1, white);

  bento_fill_rr(mp_btn_stop.x, mp_btn_stop.y, mp_btn_stop.w, mp_btn_stop.h, 12, crimson, 255U);
  text(mp_btn_stop.x + 24, mp_btn_stop.y + 13, "■ STOP", 1, white);
 } else {
  bento_dot(46, 558, 5, is_err ? crimson : mint);
  text_wrap_clip(60, 548, mp_msg[0] ? mp_msg : "LIVE STREAM", 1, is_err ? crimson : white, 54, 1, 58, 540, 660, 578);
  bento_fill_rr(mp_btn_stop.x, mp_btn_stop.y, mp_btn_stop.w, mp_btn_stop.h, 12, crimson, 255U);
  text(mp_btn_stop.x + 24, mp_btn_stop.y + 13, "■ STOP", 1, white);
 }
}

static __attribute__((unused)) void media_player_touch(int x, int y, uint64_t now_ms)
{
 if (!mp_hud_visible) {
  mp_hud_visible = 1;
  mp_hud_hide_ms = now_ms + 4500ULL;
  return;
 }
 mp_hud_hide_ms = now_ms + 4500ULL;
 if (mp_rect_hit(mp_btn_back, x, y)) {
  media_player_close(1);
  return;
 }
 if (mp_rect_hit(mp_btn_home, x, y)) {
  media_player_close(1);
  desktop_page = 0;
  return;
 }
 if (mp_rect_hit(mp_btn_stop, x, y)) {
  media_player_close(1);
  return;
 }
 int is_live = (!strcmp(mp_kind, "mjpeg") || mp_dur_s <= 0);
 if (!is_live) {
  if (mp_rect_hit(mp_btn_rwd, x, y)) { mp_send_request("seek -10"); return; }
  if (mp_rect_hit(mp_btn_fwd, x, y)) { mp_send_request("seek 10"); return; }
  if (mp_rect_hit(mp_btn_toggle, x, y)) {
   if (!strcmp(mp_state, "PAUSED")) {
    mp_send_request("resume");
    snprintf(mp_state, sizeof mp_state, "PLAYING");
   } else {
    mp_send_request("pause");
    snprintf(mp_state, sizeof mp_state, "PAUSED");
   }
   return;
  }
  if (mp_dur_s > 0 && mp_rect_hit(mp_bar_seek, x, y)) {
   int sec = ((x - mp_bar_seek.x) * mp_dur_s) / mp_bar_seek.w;
   if (sec < 0) sec = 0;
   if (sec > mp_dur_s) sec = mp_dur_s;
   char cmd[48];
   snprintf(cmd, sizeof cmd, "seek_abs %d", sec);
   mp_send_request(cmd);
   mp_pos_s = sec;
   return;
  }
 }
 if (y > 62 && y < 486) mp_hud_visible = 0;
}

#endif /* PD10_MEDIA_PLAYER_UI_H */
