/* Fullscreen 10s Mesa GLES2 boot demo: buddy jumping over hurdles on /dev/fb0. */
#include <fcntl.h>
#include <linux/fb.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include "mesa-gl.h"

static uint64_t now_ms(void)
{
 struct timespec ts;
 clock_gettime(CLOCK_MONOTONIC, &ts);
 return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000ULL);
}

static inline uint16_t rgba_to_rgb565(uint8_t r, uint8_t g, uint8_t b)
{
 return (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

int main(void)
{
 setvbuf(stdout, NULL, _IONBF, 0);
 setvbuf(stderr, NULL, _IONBF, 0);
 const int w = 1024, h = 600;
 if (mesa_gl_init(w, h) != 0) {
  fprintf(stderr, "MINI_MESA=FAIL stage=init\n");
  return 1;
 }
 fprintf(stderr, "MINI_MESA_INIT=OK renderer=%s\n", g_mesa_gl.renderer);

 int fbfd = open("/dev/fb0", O_RDWR | O_CLOEXEC);
 struct fb_fix_screeninfo finfo;
 uint16_t *fb = NULL;
 size_t fb_bytes = 0;
 int stride_px = w;
 if (fbfd >= 0 && ioctl(fbfd, FBIOGET_FSCREENINFO, &finfo) == 0 && finfo.line_length >= (unsigned)(w * 2)) {
  fb_bytes = (size_t)finfo.line_length * (size_t)h;
  void *m = mmap(NULL, fb_bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
  if (m != MAP_FAILED) {
   fb = (uint16_t *)m;
   stride_px = (int)(finfo.line_length / 2);
  }
 }

 uint8_t *rgba = malloc((size_t)w * (size_t)h * 4U);
 if (!rgba) {
  fprintf(stderr, "MINI_MESA=FAIL stage=oom\n");
  if (fb) munmap(fb, fb_bytes);
  if (fbfd >= 0) close(fbfd);
  mesa_gl_shutdown();
  return 2;
 }

 const uint64_t t0 = now_ms();
 const uint64_t duration_ms = 10000ULL;
 uint32_t frames = 0;
 const int ground_y = 440;
 const int buddy_x = 220;

 while (now_ms() - t0 < duration_ms) {
  uint64_t elapsed = now_ms() - t0;
  float t = (float)elapsed / 1000.0f;
  int scroll = (int)(t * 320.0f);

  mesa_gl_begin_frame(0xff102238U);
  /* Sky strip + ground */
  mesa_gl_draw_rect(0, 0, w, 180, 0xff16324fU);
  mesa_gl_draw_rect(0, ground_y, w, h - ground_y, 0xff264e36U);
  mesa_gl_draw_rect(0, ground_y, w, 8, 0xff46a05eU);

  /* Hurdles scrolling left */
  int min_dist = 9999;
  for (int i = 0; i < 4; i++) {
   int hx = w - ((scroll + i * 320) % (w + 320));
   mesa_gl_draw_rect(hx, ground_y - 72, 18, 72, 0xffffffffU);
   mesa_gl_draw_rect(hx - 10, ground_y - 72, 38, 16, 0xffe8483cU);
   int d = hx - buddy_x;
   if (d > -90 && d < 140) {
    int ad = d < 0 ? -d : d;
    if (ad < min_dist) min_dist = ad;
   }
  }

  /* Buddy jump arc over hurdle */
  int jump_h = 0;
  if (min_dist < 120) {
   float p = 1.0f - (float)min_dist / 120.0f;
   jump_h = (int)(p * p * 125.0f + (1.0f - p) * p * 140.0f);
  }
  int by = ground_y - 68 - jump_h;
  /* Shadow */
  int sw = 56 - jump_h / 4;
  if (sw < 20) sw = 20;
  mesa_gl_draw_rect(buddy_x + (56 - sw) / 2, ground_y + 4, sw, 10, 0xff162e20U);
  /* Body, head, eyes, feet */
  mesa_gl_draw_rect(buddy_x, by, 56, 56, 0xff44ccffU);
  mesa_gl_draw_rect(buddy_x + 8, by - 26, 40, 30, 0xff7ae0ffU);
  mesa_gl_draw_rect(buddy_x + 34, by - 18, 8, 8, 0xff102238U);
  int leg = ((int)(t * 14.0f) & 1) ? 10 : -4;
  mesa_gl_draw_rect(buddy_x + 6 + leg, by + 56, 14, 12, 0xffffc844U);
  mesa_gl_draw_rect(buddy_x + 34 - leg, by + 56, 14, 12, 0xffffc844U);

  mesa_gl_end_frame();

  if (fb && g_mesa_gl.glReadPixels) {
   g_mesa_gl.glReadPixels(0, 0, w, h, 0x1908 /* GL_RGBA */, 0x1401 /* GL_UNSIGNED_BYTE */, rgba);
   for (int y = 0; y < h; y++) {
    const uint8_t *src = rgba + (size_t)(h - 1 - y) * (size_t)w * 4U;
    uint16_t *dst = fb + (size_t)y * (size_t)stride_px;
    for (int x = 0; x < w; x++)
     dst[x] = rgba_to_rgb565(src[x * 4], src[x * 4 + 1], src[x * 4 + 2]);
   }
  }
  frames++;
  if (frames == 1U)
   fprintf(stderr, "MINI_MESA_FRAME1 ms=%llu px0=%02x%02x%02x\n",
           (unsigned long long)(now_ms() - t0), rgba[0], rgba[1], rgba[2]);
 }

 uint64_t total_ms = now_ms() - t0;
 float fps = total_ms ? (1000.0f * (float)frames / (float)total_ms) : 0.0f;
 fprintf(stderr, "MINI_MESA=PASS frames=%u ms=%llu fps=%.2f\n",
         frames, (unsigned long long)total_ms, fps);
 free(rgba);
 if (fb) munmap(fb, fb_bytes);
 if (fbfd >= 0) close(fbfd);
 mesa_gl_shutdown();
 return 0;
}
