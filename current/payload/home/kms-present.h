/* SPDX-License-Identifier: GPL-2.0-only */
/* Zero-copy double-buffered DRM KMS presenter on /dev/dri/card0 (1024x600 RGB565).
 * Pure POSIX/Linux ioctls (no libdrm). Falls back cleanly to /dev/fb0 if absent. */
#ifndef PD10_KMS_PRESENT_H
#define PD10_KMS_PRESENT_H

#include "../module/pd10-sgx-uapi.h"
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

#define KMS_TEST_FRAMES 300U
static unsigned __attribute__((unused)) kms_confirmed;
static int __attribute__((unused)) kms_failed;
static int __attribute__((unused)) kms_active = 0;
static int __attribute__((unused)) kms_fd = -1;
static int __attribute__((unused)) kms_flip_pending = 0;
static int __attribute__((unused)) kms_direct_gpu = 0;
#if defined(__linux__) && !defined(NANO_HOST_TEST)
static int kms_back = 1;
static uint32_t kms_crtc_id, kms_connector_id, kms_current_format;
static struct kms_mode_modeinfo kms_mode;
static uint32_t kms_fb_id[2] = { 0, 0 };
static uint32_t kms_handle[2] = { 0, 0 };
static uint32_t kms_prime_fb[2] = { 0, 0 };
static uint64_t kms_cookie, kms_start_ms;
static uint32_t kms_expected_fb, kms_format, kms_stride, kms_vsync;
static unsigned kms_queued, kms_busy_count, kms_timeouts;
static int kms_pending_prime, kms_blocked;
static const char *kms_build = "unknown";
static const char *kms_gradient = "unknown";
static const char *kms_path(void)
{
 if (!kms_active) return "FB0";
 if (!kms_direct_gpu) return "DRM_KMS_CPU";
 return kms_format == KMS_FORMAT_RGB565 ? "SGX_DRM_KMS_DIRECT" : "SGX_DRM_KMS_MDP";
}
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

static int kms_set_crtc(uint32_t fb)
{
 struct kms_mode_crtc crtc = {0};
 crtc.set_connectors_ptr = (uint64_t)(uintptr_t)&kms_connector_id;
 crtc.count_connectors = 1U;
 crtc.crtc_id = kms_crtc_id;
 crtc.fb_id = fb;
 crtc.mode_valid = 1U;
 crtc.mode = kms_mode;
 return ioctl(kms_fd, KMS_IOCTL_SETCRTC, &crtc);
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
  fprintf(out, "PRESENT=%s\n", kms_path());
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
 kms_current_format = 0;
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
 uint32_t crtcs[4], conns[4], encs[4], fbs[4];
 int fd, i;

 if (kms_active) return 1;
 if (kms_blocked) return 0;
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
 kms_connector_id = conns[0];
 kms_mode = modes[0];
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
 if (kms_set_crtc(kms_fb_id[0]) != 0) { kms_close(); return 0; }
 kms_current_format = KMS_FORMAT_RGB565;
 kms_back = 1;
 kms_prev_valid = 0;
 kms_flip_pending = 0;
 kms_flip_ts_ms = 0;
 kms_active = 1;
 kms_mark_summary();
 fprintf(stderr, "[nano-home] DRM KMS CPU buffers ready on /dev/dri/card0 %dx%d pitch=%u\n",
         w, h, kms_pitch);
 return 1;
#endif
}

#if defined(__linux__) && !defined(NANO_HOST_TEST)
static void kms_record(const char *phase, int error)
{
 uint64_t elapsed = kms_start_ms ? kms_mono_ms() - kms_start_ms : 0;
 FILE *f = fopen("/run/pd10/.sgx-kms.next", "w");
 if (!f) return;
 fprintf(f, "BUILD_TAG=%s\n", kms_build);
 fprintf(f, "KMS_TEST=%s PHASE=%s ERRNO=%d PRESENT=%s DIRECT_KMS=%d GRADIENT=%s\n"
            "FORMAT=%08x PITCH=%u QUEUED=%u CONFIRMED=%u TARGET=%u VSYNC=%u "
            "BUSY=%u TIMEOUTS=%u MS=%llu FPS_X100=%llu\n",
         error ? "FAIL" : kms_confirmed >= KMS_TEST_FRAMES ? "PASS" : "RUNNING",
         phase, error, kms_path(), kms_direct_gpu && kms_format == KMS_FORMAT_RGB565,
         kms_gradient, kms_format, kms_stride, kms_queued, kms_confirmed, KMS_TEST_FRAMES,
         kms_vsync, kms_busy_count, kms_timeouts, (unsigned long long)elapsed,
         elapsed ? kms_confirmed * 100000ULL / elapsed : 0ULL);
 int bad = ferror(f);
 if (!fclose(f) && !bad) rename("/run/pd10/.sgx-kms.next", "/run/pd10/sgx-kms.txt");
}

static void kms_fail(const char *phase, int error, int disable_kms)
{
 fprintf(stderr, "[kms] failure=%s errno=%d confirmed=%u\n", phase, error, kms_confirmed);
 kms_failed = 1;
 kms_direct_gpu = 0;
 kms_prev_valid = 0;
 if (disable_kms) { kms_blocked = 1; kms_close(); }
 kms_record(phase, error ? error : EIO);
 kms_mark_summary();
}

static void kms_report_display(void)
{
 FILE *f;
 if (kms_flips != 1 && kms_flips % 30 &&
     !(kms_pending_prime && (kms_confirmed == 1 || kms_confirmed == KMS_TEST_FRAMES))) return;
 f = fopen("/run/pd10/.sgx-display.next", "w");
 if (!f) return;
 fprintf(f, "FORMAT=RGB565 PRESENT=%s VSYNC=%u FLIPS=%u BUFFERS=2 PRIME_CONFIRMED=%u\n",
         kms_path(), kms_vsync, kms_flips, kms_confirmed);
 if (!fclose(f)) rename("/run/pd10/.sgx-display.next", "/run/pd10/sgx-display.txt");
}

static int kms_complete(void)
{
 struct drm_pd10_sgx_kms_status st = {0};
 if (ioctl(kms_fd, DRM_IOCTL_PD10_SGX_KMS_STATUS, &st) < 0) {
  kms_fail("STATUS", errno, 1);
  return 0;
 }
 if (st.fb_id != kms_expected_fb || st.error || (kms_flips && st.vsync == kms_vsync)) {
  kms_fail("DPI_OR_MDP", st.error ? (int)st.error : EIO, 1);
  return 0;
 }
 kms_vsync = st.vsync;
 kms_flip_pending = 0;
 kms_direct_gpu = kms_pending_prime;
 kms_flips++;
 if (kms_pending_prime) {
  kms_confirmed++;
  if (kms_confirmed == 1 || kms_confirmed == KMS_TEST_FRAMES) {
   kms_record("DPI", 0);
   kms_mark_summary();
  }
 }
 kms_report_display();
 return 1;
}

/* drm_event_vblank has an 8-byte header followed by the u64 user cookie. */
static int kms_matching_flip(const unsigned char *data, size_t n)
{
 while (n >= 8) {
  uint32_t type, len;
  uint64_t cookie;
  memcpy(&type, data, 4);
  memcpy(&len, data+4, 4);
  if (len < 8 || len > n) return 0;
  if (type == 2U && len >= 32) {
   memcpy(&cookie, data+8, 8);
   if (cookie == kms_cookie) return 1;
  }
  n -= len;
  data += len;
 }
 return 0;
}

static int kms_queue(uint32_t fb, int prime, uint32_t format)
{
 if (format != kms_current_format) {
  /* Legacy PAGE_FLIP requires the new framebuffer to match the
   * current pixel format. SETCRTC applies the same mode with the new FB. */
  if (kms_set_crtc(fb) != 0) {
   kms_fail("SETCRTC_FORMAT", errno, !prime);
   return 0;
  }
  fprintf(stderr, "[kms] format %08x -> %08x via SETCRTC fb=%u\n",
          kms_current_format, format, fb);
  kms_current_format = format;
  kms_pending_prime = prime;
  kms_expected_fb = fb;
  if (prime) kms_queued++;
  return kms_complete();
 }
 struct kms_mode_page_flip pf = { kms_crtc_id, fb, 1U, 0U, ++kms_cookie };
 for (int attempt = 0; ; ++attempt) {
  if (ioctl(kms_fd, KMS_IOCTL_PAGE_FLIP, &pf) == 0) break;
  if (errno == EBUSY) kms_busy_count++;
  if (errno != EBUSY || attempt == 3) {
   kms_fail(prime ? "PAGE_FLIP" : "CPU_FLIP", errno, !prime);
   return 0;
  }
  (void)poll(NULL, 0, 1);
 }
 kms_pending_prime = prime;
 kms_expected_fb = fb;
 kms_flip_pending = 1;
 kms_flip_ts_ms = kms_mono_ms();
 if (prime) kms_queued++;
 return 1;
}
#endif

static void __attribute__((unused)) kms_drain_events(void)
{
#if defined(__linux__) && !defined(NANO_HOST_TEST)
 struct pollfd pfd = { kms_fd, POLLIN, 0 };
 unsigned char buf[512];
 if (!kms_active || !kms_flip_pending) return;
 if (poll(&pfd, 1, 0) > 0 && (pfd.revents & POLLIN)) {
  ssize_t n = read(kms_fd, buf, sizeof buf);
  if (n > 0 && kms_matching_flip(buf, (size_t)n)) { kms_complete(); return; }
 }
 if (kms_mono_ms() - kms_flip_ts_ms >= 300ULL) {
  kms_timeouts++;
  kms_fail("EVENT_TIMEOUT", ETIMEDOUT, 1);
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

/* Takes ownership of the fd. A queued flip is not a displayed frame. */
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
 int rgb = fmt == KMS_FORMAT_RGB565;
 int xr = fmt == KMS_FORMAT_XRGB8888 || fmt == KMS_FORMAT_ARGB8888;
 kms_format = fmt;
 kms_stride = pitch;
 if (dmabuf_fd < 0 || !kms_active || kms_flip_pending || w != 1024 || h != 600 ||
     !(rgb ? pitch == 2048 : xr && pitch >= 4096 && !(pitch & 3))) {
  if (dmabuf_fd >= 0) close(dmabuf_fd);
  kms_fail("LAYOUT", EINVAL, kms_flip_pending);
  return 0;
 }
 memset(&ph, 0, sizeof ph);
 ph.fd = dmabuf_fd;
 if (ioctl(kms_fd, KMS_IOCTL_PRIME_FD_TO_HND, &ph) != 0 || !ph.handle) {
  int e = errno;
  close(dmabuf_fd);
  kms_fail("PRIME", e, 0);
  return 0;
 }
 close(dmabuf_fd);
 memset(&fb, 0, sizeof fb);
 fb.width = w;
 fb.height = h;
 fb.pixel_format = fmt;
 fb.handles[0] = ph.handle;
 fb.pitches[0] = pitch;
 int rc = ioctl(kms_fd, KMS_IOCTL_ADDFB2, &fb);
 int e = errno;
 /* The framebuffer holds a GEM reference. Do not retain duplicate PRIME handles. */
 struct kms_gem_close cl = { ph.handle, 0U };
 (void)ioctl(kms_fd, KMS_IOCTL_GEM_CLOSE, &cl);
 if (rc != 0 || !fb.fb_id) {
  kms_fail("ADDFB2", e, 0);
  return 0;
 }
 if (!kms_queue(fb.fb_id, 1, fmt)) {
  if (kms_fd >= 0) (void)ioctl(kms_fd, KMS_IOCTL_RMFB, &fb.fb_id);
  return 0;
 }
 if (kms_prime_fb[kms_prime_slot])
  (void)ioctl(kms_fd, KMS_IOCTL_RMFB, &kms_prime_fb[kms_prime_slot]);
 kms_prime_fb[kms_prime_slot] = fb.fb_id;
 kms_prime_slot ^= 1;
 kms_prev_valid = 0;
 return 1;
#endif
}

static int __attribute__((unused)) kms_flip_direct(int x0, int y0, int x1, int y1)
{
#if !defined(__linux__) || defined(NANO_HOST_TEST)
 (void)x0; (void)y0; (void)x1; (void)y1;
 return 0;
#else
 if (!kms_active || kms_flip_pending || !kms_map[kms_back]) return 0;
 if (!kms_queue(kms_fb_id[kms_back], 0, KMS_FORMAT_RGB565)) return 0;
 kms_prev_x0 = x0; kms_prev_y0 = y0;
 kms_prev_x1 = x1; kms_prev_y1 = y1;
 kms_prev_valid = 1;
 kms_back ^= 1;

 return 1;
#endif
}

#endif
