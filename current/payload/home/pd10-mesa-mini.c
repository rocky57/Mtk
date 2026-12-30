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
 const int rw = 512, rh = 300;
 const int fw = 1024, fh = 600;
 if (mesa_gl_init(rw, rh) != 0) {
  fprintf(stderr, "MINI_MESA=FAIL stage=init\n");
  return 1;
 }
 fprintf(stderr, "MINI_MESA_INIT=OK renderer=%s res=%dx%d\n", g_mesa_gl.renderer, rw, rh);

 int fbfd = open("/dev/fb0", O_RDWR | O_CLOEXEC);
 struct fb_fix_screeninfo finfo;
 uint16_t *fb = NULL;
 size_t fb_bytes = 0;
 int stride_px = fw;
 if (fbfd >= 0 && ioctl(fbfd, FBIOGET_FSCREENINFO, &finfo) == 0 && finfo.line_length >= (unsigned)(fw * 2)) {
  fb_bytes = (size_t)finfo.line_length * (size_t)fh;
  void *m = mmap(NULL, fb_bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
  if (m != MAP_FAILED) {
   fb = (uint16_t *)m;
   stride_px = (int)(finfo.line_length / 2);
  }
 }

 uint8_t *rgba = malloc((size_t)rw * (size_t)rh * 4U);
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
 const int ground_y = 220;
 const int buddy_x = 110;

 while (now_ms() - t0 < duration_ms) {
  uint64_t elapsed = now_ms() - t0;
  float t = (float)elapsed / 1000.0f;
  int scroll = (int)(t * 180.0f);

  mesa_gl_begin_frame(0xff102238U);
  /* Sky gradient card + ground */
  mesa_gl_draw_rr_grad(0, 0, rw, 100, 0.0f, 0xff0d1b2eU, 0xff1c3f63U, 0x00000000U);
  mesa_gl_draw_rr_grad(0, ground_y, rw, rh - ground_y, 0.0f, 0xff2b5c3fU, 0xff162e20U, 0x00000000U);
  mesa_gl_draw_rect(0, ground_y, rw, 4, 0xff46a05eU);

  /* Hurdles scrolling left */
  int min_dist = 9999;
  for (int i = 0; i < 4; i++) {
   int hx = rw - ((scroll + i * 160) % (rw + 160));
   mesa_gl_draw_rect(hx, ground_y - 36, 9, 36, 0xffffffffU);
   mesa_gl_draw_rect(hx - 5, ground_y - 36, 19, 8, 0xffe8483cU);
   int d = hx - buddy_x;
   if (d > -45 && d < 70) {
    int ad = d < 0 ? -d : d;
    if (ad < min_dist) min_dist = ad;
   }
  }

  /* Buddy jump arc over hurdle */
  int jump_h = 0;
  if (min_dist < 60) {
   float p = 1.0f - (float)min_dist / 60.0f;
   jump_h = (int)(p * p * 64.0f + (1.0f - p) * p * 70.0f);
  }
  int by = ground_y - 34 - jump_h;
  /* Soft GPU drop shadow + rounded gradient Buddy body */
  int sw = 28 - jump_h / 4;
  if (sw < 10) sw = 10;
  mesa_gl_draw_shadow(buddy_x + (28 - sw) / 2, ground_y + 2, sw, 5, 3.0f, 4.0f, 0.55f);
  mesa_gl_draw_rr_grad(buddy_x, by, 28, 28, 7.0f, 0xff56d4ffU, 0xff1c88c4U, 0x80ffffffU);
  mesa_gl_draw_rr_grad(buddy_x + 4, by - 13, 20, 15, 5.0f, 0xff9aeaffU, 0xff56ccffU, 0x80ffffffU);
  mesa_gl_draw_rect(buddy_x + 17, by - 9, 4, 4, 0xff102238U);
  int leg = ((int)(t * 14.0f) & 1) ? 5 : -2;
  mesa_gl_draw_rect(buddy_x + 3 + leg, by + 28, 7, 6, 0xffffc844U);
  mesa_gl_draw_rect(buddy_x + 17 - leg, by + 28, 7, 6, 0xffffc844U);

  if (fb && g_mesa_gl.glReadPixels) {
   g_mesa_gl.glReadPixels(0, 0, rw, rh, 0x1908 /* GL_RGBA */, 0x1401 /* GL_UNSIGNED_BYTE */, rgba);
   for (int y = 0; y < rh; y++) {
    const uint8_t *src = rgba + (size_t)(rh - 1 - y) * (size_t)rw * 4U;
    uint16_t *dst0 = fb + (size_t)(y * 2) * (size_t)stride_px;
    uint16_t *dst1 = dst0 + stride_px;
    for (int x = 0; x < rw; x++) {
     uint16_t c = rgba_to_rgb565(src[x * 4], src[x * 4 + 1], src[x * 4 + 2]);
     dst0[x * 2] = c;
     dst0[x * 2 + 1] = c;
     dst1[x * 2] = c;
     dst1[x * 2 + 1] = c;
    }
   }
  }
  mesa_gl_end_frame();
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
