/* SPDX-License-Identifier: GPL-2.0-only */
/* Zero-copy double-buffered DRM KMS presenter on /dev/dri/card0 (1024x600 RGB565).
 * Pure POSIX/Linux ioctls (no libdrm). Falls back cleanly to /dev/fb0 if absent. */
#ifndef PD10_KMS_PRESENT_H
#define PD10_KMS_PRESENT_H

#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#ifdef __linux__
#include <poll.h>
#include <sys/mman.h>
#include <time.h>
#endif

#ifndef NANO_HOST_TEST
struct kms_mode_modeinfo {
 uint32_t clock;
 uint16_t hdisplay, hsync_start, hsync_end, htotal, hskew;
 uint16_t vdisplay, vsync_start, vsync_end, vtotal, vscan;
 uint32_t vrefresh, flags, type;
 char name[32];
};

struct kms_mode_card_res {
 uint64_t fb_id_ptr, crtc_id_ptr, connector_id_ptr, encoder_id_ptr;
 uint32_t count_fbs, count_crtcs, count_connectors, count_encoders;
 uint32_t min_width, max_width, min_height, max_height;
};

struct kms_mode_get_connector {
 uint64_t encoders_ptr, modes_ptr, props_ptr, prop_values_ptr;
 uint32_t count_modes, count_props, count_encoders;
 uint32_t encoder_id, connector_id, connector_type, connector_type_id;
 uint32_t connection, mm_width, mm_height, subpixel, pad;
};

struct kms_mode_crtc {
 uint64_t set_connectors_ptr;
 uint32_t count_connectors, crtc_id, fb_id, x, y, gamma_size, mode_valid;
 struct kms_mode_modeinfo mode;
};

struct kms_mode_page_flip {
 uint32_t crtc_id, fb_id, flags, reserved;
 uint64_t user_data;
};

struct kms_mode_create_dumb {
 uint32_t height, width, bpp, flags, handle, pitch;
 uint64_t size;
};

struct kms_mode_map_dumb {
 uint32_t handle, pad;
 uint64_t offset;
};

struct kms_mode_destroy_dumb {
 uint32_t handle;
};

struct kms_mode_fb_cmd2 {
 uint32_t fb_id, width, height, pixel_format, flags;
 uint32_t handles[4], pitches[4], offsets[4];
 uint64_t modifier[4];
};

struct kms_prime_handle {
 uint32_t handle, flags;
 int32_t fd;
};

struct kms_gem_close {
 uint32_t handle, pad;
};

#define KMS_IOCTL_GEM_CLOSE       _IOW('d', 0x09, struct kms_gem_close)
#define KMS_IOCTL_PRIME_FD_TO_HND _IOWR('d', 0x2E, struct kms_prime_handle)
#define KMS_IOCTL_GETRESOURCES    _IOWR('d', 0xA0, struct kms_mode_card_res)
#define KMS_IOCTL_SETCRTC         _IOWR('d', 0xA2, struct kms_mode_crtc)
#define KMS_IOCTL_GETCONNECTOR    _IOWR('d', 0xA7, struct kms_mode_get_connector)
#define KMS_IOCTL_RMFB            _IOWR('d', 0xAF, unsigned int)
#define KMS_IOCTL_PAGE_FLIP       _IOWR('d', 0xB0, struct kms_mode_page_flip)
#define KMS_IOCTL_CREATE_DUMB     _IOWR('d', 0xB2, struct kms_mode_create_dumb)
#define KMS_IOCTL_MAP_DUMB        _IOWR('d', 0xB3, struct kms_mode_map_dumb)
#define KMS_IOCTL_DESTROY_DUMB    _IOWR('d', 0xB4, struct kms_mode_destroy_dumb)
#define KMS_IOCTL_ADDFB2          _IOWR('d', 0xB8, struct kms_mode_fb_cmd2)
#define KMS_FORMAT_RGB565         0x36314752U
#define KMS_FORMAT_XRGB8888       0x34325258U
#define KMS_FORMAT_ARGB8888       0x34325241U
#endif

static int __attribute__((unused)) kms_active = 0;
static int __attribute__((unused)) kms_fd = -1;
static int __attribute__((unused)) kms_flip_pending = 0;
static int __attribute__((unused)) kms_direct_gpu = 0;
#if defined(__linux__) && !defined(NANO_HOST_TEST)
static int kms_back = 1;
static uint32_t kms_crtc_id = 0;
static uint32_t kms_fb_id[2] = { 0, 0 };
static uint32_t kms_handle[2] = { 0, 0 };
static uint32_t kms_prime_fb[2] = { 0, 0 };
static uint32_t kms_prime_hnd[2] = { 0, 0 };
static int kms_prime_slot = 0;
static uint32_t kms_pitch = 0;
static size_t kms_size[2] = { 0, 0 };
static void *kms_map[2] = { NULL, NULL };
static unsigned kms_flips = 0;
static uint64_t kms_flip_ts_ms = 0;
static int kms_prev_valid = 0, kms_prev_x0 = 0, kms_prev_y0 = 0, kms_prev_x1 = 0, kms_prev_y1 = 0;

static uint64_t kms_mono_ms(void)
{
 struct timespec ts;
 if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0ULL;
 return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000L);
}

static void kms_mark_summary(void)
{
 FILE *in = fopen("/run/pd10/sgx-summary.txt", "r");
 if (!in) return;
 FILE *out = fopen("/run/pd10/.sgx-summary.kms", "w");
 if (out) {
  char line[192];
  while (fgets(line, sizeof line, in))
   if (strncmp(line, "PRESENT=", 8)) fputs(line, out);
  fprintf(out, "PRESENT=%s\n", kms_direct_gpu ? "SGX_DRM_KMS_DIRECT" : "DRM_KMS_ZERO_COPY");
  int bad = ferror(in) || ferror(out);
  if (!fclose(out) && !bad)
   rename("/run/pd10/.sgx-summary.kms", "/run/pd10/sgx-summary.txt");
 }
 fclose(in);
}
#endif

static void __attribute__((unused)) kms_close(void)
{
#if defined(__linux__) && !defined(NANO_HOST_TEST)
 int i;
 if (kms_fd < 0) return;
 for (i = 1; i >= 0; i--) {
  if (kms_prime_fb[i]) {
   unsigned int fid = kms_prime_fb[i];
   (void)ioctl(kms_fd, KMS_IOCTL_RMFB, &fid);
   kms_prime_fb[i] = 0;
  }
  if (kms_prime_hnd[i]) {
   struct kms_gem_close cl = { kms_prime_hnd[i], 0U };
   (void)ioctl(kms_fd, KMS_IOCTL_GEM_CLOSE, &cl);
   kms_prime_hnd[i] = 0;
  }
  if (kms_fb_id[i]) {
   unsigned int fid = kms_fb_id[i];
   (void)ioctl(kms_fd, KMS_IOCTL_RMFB, &fid);
   kms_fb_id[i] = 0;
  }
  if (kms_map[i]) {
   (void)munmap(kms_map[i], kms_size[i]);
   kms_map[i] = NULL;
  }
  if (kms_handle[i]) {
   struct kms_mode_destroy_dumb dd;
   dd.handle = kms_handle[i];
   (void)ioctl(kms_fd, KMS_IOCTL_DESTROY_DUMB, &dd);
   kms_handle[i] = 0;
  }
 }
 close(kms_fd);
 kms_fd = -1;
 kms_prev_valid = 0;
 kms_flip_ts_ms = 0;
#endif
 kms_active = 0;
 kms_flip_pending = 0;
 kms_direct_gpu = 0;
}

static int __attribute__((unused)) kms_try_init(int w, int h)
{
#if !defined(__linux__) || defined(NANO_HOST_TEST)
 (void)w; (void)h;
 return 0;
#else
 static time_t last_try = 0;
 time_t now;
 struct kms_mode_card_res res;
 struct kms_mode_get_connector conn;
 struct kms_mode_modeinfo modes[4];
 struct kms_mode_crtc crtc;
 uint32_t crtcs[4], conns[4], encs[4], fbs[4];
 int fd, i;

 if (kms_active) return 1;
 now = time(NULL);
 if (now == last_try) return 0;
 last_try = now;
 if (access("/dev/dri/card0", R_OK | W_OK) != 0) return 0;

 fd = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
 if (fd < 0) return 0;
 memset(&res, 0, sizeof res);
 res.fb_id_ptr = (uint64_t)(uintptr_t)fbs;
 res.crtc_id_ptr = (uint64_t)(uintptr_t)crtcs;
 res.connector_id_ptr = (uint64_t)(uintptr_t)conns;
 res.encoder_id_ptr = (uint64_t)(uintptr_t)encs;
 res.count_fbs = 4U; res.count_crtcs = 4U;
 res.count_connectors = 4U; res.count_encoders = 4U;
 if (ioctl(fd, KMS_IOCTL_GETRESOURCES, &res) != 0 ||
     !res.count_crtcs || !res.count_connectors) {
  close(fd);
  return 0;
 }
 memset(&conn, 0, sizeof conn);
 memset(modes, 0, sizeof modes);
 conn.connector_id = conns[0];
 conn.modes_ptr = (uint64_t)(uintptr_t)modes;
 conn.count_modes = 4U;
 if (ioctl(fd, KMS_IOCTL_GETCONNECTOR, &conn) != 0 || !conn.count_modes ||
     modes[0].hdisplay != (uint16_t)w || modes[0].vdisplay != (uint16_t)h) {
  close(fd);
  return 0;
 }
 kms_fd = fd;
 kms_crtc_id = crtcs[0];
 for (i = 0; i < 2; i++) {
  struct kms_mode_create_dumb d;
  struct kms_mode_map_dumb m;
  struct kms_mode_fb_cmd2 f;
  memset(&d, 0, sizeof d);
  d.width = (uint32_t)w; d.height = (uint32_t)h; d.bpp = 16U;
  if (ioctl(fd, KMS_IOCTL_CREATE_DUMB, &d) != 0) { kms_close(); return 0; }
  kms_handle[i] = d.handle;
  kms_size[i] = (size_t)d.size;
  kms_pitch = d.pitch;
  memset(&m, 0, sizeof m);
  m.handle = d.handle;
  if (ioctl(fd, KMS_IOCTL_MAP_DUMB, &m) != 0) { kms_close(); return 0; }
  kms_map[i] = mmap(NULL, kms_size[i], PROT_READ | PROT_WRITE, MAP_SHARED, fd, (off_t)m.offset);
  if (kms_map[i] == MAP_FAILED) { kms_map[i] = NULL; kms_close(); return 0; }
  memset(kms_map[i], 0, kms_size[i]);
  memset(&f, 0, sizeof f);
  f.width = d.width; f.height = d.height;
  f.pixel_format = KMS_FORMAT_RGB565;
  f.handles[0] = d.handle; f.pitches[0] = d.pitch;
  if (ioctl(fd, KMS_IOCTL_ADDFB2, &f) != 0) { kms_close(); return 0; }
  kms_fb_id[i] = f.fb_id;
 }
 memset(&crtc, 0, sizeof crtc);
 crtc.set_connectors_ptr = (uint64_t)(uintptr_t)&conns[0];
 crtc.count_connectors = 1U;
 crtc.crtc_id = kms_crtc_id;
 crtc.fb_id = kms_fb_id[0];
 crtc.mode_valid = 1U;
 crtc.mode = modes[0];
 if (ioctl(fd, KMS_IOCTL_SETCRTC, &crtc) != 0) { kms_close(); return 0; }
 kms_back = 1;
 kms_prev_valid = 0;
 kms_flip_pending = 0;
 kms_flip_ts_ms = 0;
 kms_active = 1;
 kms_mark_summary();
 fprintf(stderr, "[nano-home] DRM KMS zero-copy active on /dev/dri/card0 %dx%d pitch=%u\n",
         w, h, kms_pitch);
 return 1;
#endif
}

static void __attribute__((unused)) kms_drain_events(void)
{
#if defined(__linux__) && !defined(NANO_HOST_TEST)
 struct pollfd pfd;
 unsigned char evbuf[64];
 if (!kms_active || kms_fd < 0 || !kms_flip_pending) return;
 pfd.fd = kms_fd; pfd.events = POLLIN; pfd.revents = 0;
 while (poll(&pfd, 1, 0) > 0 && (pfd.revents & POLLIN)) {
  if (read(kms_fd, evbuf, sizeof evbuf) <= 0) break;
  kms_flip_pending = 0;
  kms_flip_ts_ms = 0;
  pfd.revents = 0;
 }
 if (kms_flip_pending && kms_flip_ts_ms) {
  uint64_t now_ms = kms_mono_ms();
  if (now_ms >= kms_flip_ts_ms && now_ms - kms_flip_ts_ms >= 300ULL) {
   fprintf(stderr, "[nano-home] KMS flip event timeout (>300ms), clearing pending\n");
   fflush(stderr);
   kms_flip_pending = 0;
   kms_flip_ts_ms = 0;
  }
 }
#endif
}

static uint16_t __attribute__((unused)) *kms_prepare_backbuffer(int w, int h, int full_redraw)
{
#if !defined(__linux__) || defined(NANO_HOST_TEST)
 (void)w; (void)h; (void)full_redraw;
 return NULL;
#else
 kms_drain_events();
 if (!kms_active || kms_fd < 0 || kms_flip_pending || !kms_map[kms_back] || kms_pitch != (uint32_t)w * 2U)
  return NULL;
 if (!full_redraw && kms_prev_valid && kms_map[kms_back ^ 1]) {
  int x0 = kms_prev_x0 < 0 ? 0 : kms_prev_x0;
  int y0 = kms_prev_y0 < 0 ? 0 : kms_prev_y0;
  int x1 = kms_prev_x1 > w ? w : kms_prev_x1;
  int y1 = kms_prev_y1 > h ? h : kms_prev_y1;
  if (x1 > x0 && y1 > y0) {
   const uint16_t *front = (const uint16_t *)kms_map[kms_back ^ 1];
   uint16_t *back = (uint16_t *)kms_map[kms_back];
   if (x0 == 0 && x1 == w) {
    memcpy(back + (size_t)y0 * (size_t)w, front + (size_t)y0 * (size_t)w,
           (size_t)(y1 - y0) * (size_t)w * 2U);
   } else {
    size_t rb = (size_t)(x1 - x0) * 2U;
    for (int y = y0; y < y1; y++)
     memcpy(back + (size_t)y * (size_t)w + (size_t)x0,
            front + (size_t)y * (size_t)w + (size_t)x0, rb);
   }
  }
 }
 return (uint16_t *)kms_map[kms_back];
#endif
}

static void __attribute__((unused)) kms_report_display(void)
{
#if defined(__linux__) && !defined(NANO_HOST_TEST)
 FILE *f;
 if (!kms_active) return;
 if (kms_flips != 1U && (kms_flips % 30U) != 0U) return;
 f = fopen("/run/pd10/.sgx-display.next", "w");
 if (!f) return;
 fprintf(f, "FORMAT=RGB565 PRESENT=%s VSYNC=1 FLIPS=%u BUFFERS=2\n",
         kms_direct_gpu ? "SGX_DRM_KMS_DIRECT" : "DRM_KMS_ZERO_COPY", kms_flips);
 if (!fclose(f)) rename("/run/pd10/.sgx-display.next", "/run/pd10/sgx-display.txt");
#endif
}

/* Zero-copy SGX531 -> DRM KMS direct scanout via PRIME DMA-BUF fd.
 * Always takes ownership of dmabuf_fd and closes it. Returns 1 on flip queued, 0 on fallback. */
static int __attribute__((unused)) kms_present_dmabuf(
 int dmabuf_fd, uint32_t w, uint32_t h, uint32_t pitch, uint32_t fmt)
{
#if !defined(__linux__) || defined(NANO_HOST_TEST)
 (void)w; (void)h; (void)pitch; (void)fmt;
 if (dmabuf_fd >= 0) close(dmabuf_fd);
 return 0;
#else
 struct kms_prime_handle ph;
 struct kms_mode_fb_cmd2 fb;
 struct kms_mode_page_flip pf;
 int slot;
 static int err_logged = 0;

 if (dmabuf_fd < 0) return 0;
 if (!kms_active || kms_fd < 0 ||
     (fmt != KMS_FORMAT_RGB565 && fmt != KMS_FORMAT_XRGB8888 && fmt != KMS_FORMAT_ARGB8888) || !pitch) {
  if (!err_logged++)
   fprintf(stderr, "[kms] dmabuf reject active=%d fd=%d fmt=0x%08x pitch=%u\n", kms_active, kms_fd, fmt, pitch);
  close(dmabuf_fd);
  return 0;
 }
 kms_drain_events();
 if (kms_flip_pending) {
  close(dmabuf_fd);
  return 1;
 }
 memset(&ph, 0, sizeof ph);
 ph.fd = dmabuf_fd;
 if (ioctl(kms_fd, KMS_IOCTL_PRIME_FD_TO_HND, &ph) != 0 || !ph.handle) {
  if (!err_logged++)
   fprintf(stderr, "[kms] PRIME_FD_TO_HND failed errno=%d hnd=%u\n", errno, ph.handle);
  close(dmabuf_fd);
  return 0;
 }
 close(dmabuf_fd);
 memset(&fb, 0, sizeof fb);
 fb.width = w;
 fb.height = h;
 fb.pixel_format = fmt;
 fb.handles[0] = ph.handle;
 fb.pitches[0] = pitch;
 if (ioctl(kms_fd, KMS_IOCTL_ADDFB2, &fb) != 0 || !fb.fb_id) {
  if (!err_logged++)
   fprintf(stderr, "[kms] ADDFB2 failed errno=%d fmt=0x%08x %ux%u pitch=%u\n", errno, fmt, w, h, pitch);
  struct kms_gem_close cl = { ph.handle, 0U };
  (void)ioctl(kms_fd, KMS_IOCTL_GEM_CLOSE, &cl);
  return 0;
 }
 memset(&pf, 0, sizeof pf);
 pf.crtc_id = kms_crtc_id;
 pf.fb_id = fb.fb_id;
 pf.flags = 1U; /* DRM_MODE_PAGE_FLIP_EVENT */
 if (ioctl(kms_fd, KMS_IOCTL_PAGE_FLIP, &pf) != 0) {
  int e = errno;
  unsigned int fid = fb.fb_id;
  struct kms_gem_close cl = { ph.handle, 0U };
  (void)ioctl(kms_fd, KMS_IOCTL_RMFB, &fid);
  (void)ioctl(kms_fd, KMS_IOCTL_GEM_CLOSE, &cl);
  if (e != EBUSY && !err_logged++)
   fprintf(stderr, "[kms] PAGE_FLIP failed errno=%d fb=%u fmt=0x%08x\n", e, fid, fmt);
  return (e == EBUSY) ? 1 : 0;
 }
 slot = kms_prime_slot;
 if (kms_prime_fb[slot]) {
  unsigned int old_fid = kms_prime_fb[slot];
  (void)ioctl(kms_fd, KMS_IOCTL_RMFB, &old_fid);
 }
 if (kms_prime_hnd[slot]) {
  struct kms_gem_close cl = { kms_prime_hnd[slot], 0U };
  (void)ioctl(kms_fd, KMS_IOCTL_GEM_CLOSE, &cl);
 }
 kms_prime_fb[slot] = fb.fb_id;
 kms_prime_hnd[slot] = ph.handle;
 kms_prime_slot ^= 1;
 kms_flip_pending = 1;
 kms_flip_ts_ms = kms_mono_ms();
 kms_direct_gpu = 1;
 kms_prev_valid = 0;
 kms_flips++;
 if (kms_flips == 1U || kms_flips == 30U) kms_mark_summary();
 kms_report_display();
 return 1;
#endif
}

static int __attribute__((unused)) kms_flip_direct(int x0, int y0, int x1, int y1)
{
#if !defined(__linux__) || defined(NANO_HOST_TEST)
 (void)x0; (void)y0; (void)x1; (void)y1;
 return 0;
#else
 struct kms_mode_page_flip pf;
 if (!kms_active || kms_fd < 0 || !kms_map[kms_back]) return 0;
 memset(&pf, 0, sizeof pf);
 pf.crtc_id = kms_crtc_id;
 pf.fb_id = kms_fb_id[kms_back];
 pf.flags = 1U; /* DRM_MODE_PAGE_FLIP_EVENT */
 if (ioctl(kms_fd, KMS_IOCTL_PAGE_FLIP, &pf) < 0) {
  if (errno == EBUSY) return 1;
  kms_close();
  return 0;
 }
 kms_flip_pending = 1;
 kms_flip_ts_ms = kms_mono_ms();
 kms_prev_x0 = x0; kms_prev_y0 = y0;
 kms_prev_x1 = x1; kms_prev_y1 = y1;
 kms_prev_valid = 1;
 kms_back ^= 1;
 kms_flips++;
 if (kms_flips == 1U || kms_flips == 30U) kms_mark_summary();
 kms_report_display();
 return 1;
#endif
}

#endif
