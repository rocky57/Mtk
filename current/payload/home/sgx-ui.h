/* SPDX-License-Identifier: GPL-2.0-only */
/* Native touchscreen SGX531 GPU live render screen for Nano Home (Stage-5c).
 * Renders a 256x128 RGB565 frame into a DRM GEM BO via 128 hardware USSE
 * DRM_IOCTL_PD10_SGX_SUBMIT jobs on /dev/dri/renderD128, reads back via
 * DRM_IOCTL_PD10_SGX_BO_READ, blits 2x (512x256) into Nano Home's own pixels[]
 * buffer (no /dev/fb0 ownership conflict), and records /run/pd10/sgx-ui.txt. */
#ifndef NANO_SGX_UI_H
#define NANO_SGX_UI_H

#include "../module/pd10-sgx-uapi.h"

#ifndef SGX_UI_OPEN
#define SGX_UI_OPEN(path, flags) open((path), (flags))
#endif
#ifndef SGX_UI_IOCTL
#define SGX_UI_IOCTL(fd, req, arg) ioctl((fd), (req), (arg))
#endif
#ifndef SGX_UI_CLOSE
#define SGX_UI_CLOSE(fd) close((fd))
#endif

#define SGX_UI_W 256U
#define SGX_UI_H 128U
#define SGX_UI_BYTES (SGX_UI_W * SGX_UI_H * 2U)
#define SGX_UI_SUBMITS 128U /* 128 submits * 128 dwords = 65536 B */

struct sgx_ui_gem_close {
 uint32_t handle;
 uint32_t pad;
};
#define SGX_UI_DRM_GEM_CLOSE _IOW('d', 0x09, struct sgx_ui_gem_close)

static int sgx_screen;
static int sgx_ui_have_frame;
static unsigned sgx_ui_preset;
static unsigned sgx_ui_runs;
static unsigned sgx_ui_errors;
static unsigned sgx_ui_anim_frame;
static int sgx_ui_anim_active;
static uint64_t sgx_ui_anim_next_ms;
static uint16_t sgx_ui_frame[SGX_UI_W * SGX_UI_H];
static char sgx_ui_status[160] = "SGX531 IDLE: naciśnij RENDERUJ NA GPU";
static char sgx_ui_detail[160] = "Urządzenie: /dev/dri/renderD128 (256x128 RGB565 -> 512x256 2x)";

static const char *sgx_ui_preset_name(void) {
 static const char *names[4] = {"NEON STRIPES", "CYBER CHECKER", "AURORA BARS", "ANIMACJA GPU"};
 return names[sgx_ui_preset % 4U];
}

static void sgx_ui_write_log(const char *line1, const char *line2) {
 char target[PATH_MAX], tmp[PATH_MAX], body[384];
 if (!music_path(target, sizeof target, "sgx-ui.txt") ||
     !music_path(tmp, sizeof tmp, ".sgx-ui.XXXXXX")) return;
 int n = snprintf(body, sizeof body, "%s\n%s\n", line1, line2);
 if (n <= 0 || (size_t)n >= sizeof body) return;
 int fd = mkstemp(tmp), ok = fd >= 0;
 if (ok) {
  ok = !fchmod(fd, 0600) && write(fd, body, (size_t)n) == n;
  if (close(fd)) ok = 0;
 }
 if (!ok || rename(tmp, target) != 0) {
  if (tmp[0]) (void)unlink(tmp);
 }
}

static uint64_t sgx_ui_now_usec(void) {
 struct timespec ts;
 if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
 return (uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)(ts.tv_nsec / 1000L);
}

static void sgx_ui_preset_row(unsigned preset, unsigned job, uint32_t *pat,
                              uint32_t *c0, uint32_t *c1) {
 unsigned band = (job / 16U) & 3U;
 if ((preset % 4U) == 0U) {
  static const uint32_t p0[4] = {0x07ff07ffU, 0xf81ff81fU, 0x07e007e0U, 0xffe0ffe0U};
  static const uint32_t p1[4] = {0x001f001fU, 0x18c318c3U, 0x03ef03efU, 0xf800f800U};
  *pat = PD10_SGX_PAT_STRIPES;
  *c0 = p0[band];
  *c1 = p1[band];
 } else if ((preset % 4U) == 1U) {
  *pat = PD10_SGX_PAT_CHECKER;
  *c0 = (band & 1U) ? 0x07e0f800U : 0x07ff001fU;
  *c1 = (band & 1U) ? 0x001fffe0U : 0xf81f07e0U;
 } else if ((preset % 4U) == 2U) {
  static const uint32_t a0[4] = {0x041f041fU, 0x05ff05ffU, 0x07f007f0U, 0x7fe07fe0U};
  static const uint32_t a1[4] = {0x381f381fU, 0x781f781fU, 0x04100410U, 0x02100210U};
  *pat = (job & 4U) ? PD10_SGX_PAT_SOLID : PD10_SGX_PAT_STRIPES;
  *c0 = a0[band];
  *c1 = a1[band];
 } else {
  static const uint32_t pal[8] = {
   0x07ff07ffU, 0x05ff05ffU, 0x041f041fU, 0x781f781fU,
   0xf81ff81fU, 0xf800f800U, 0xffe0ffe0U, 0x07e007e0U
  };
  unsigned phase = (job + sgx_ui_anim_frame * 4U);
  unsigned wave = ((phase / 6U) + (sgx_ui_anim_frame & 7U)) & 7U;
  unsigned next = (wave + 3U) & 7U;
  unsigned checker = ((phase / 8U) + sgx_ui_anim_frame) & 1U;
  *pat = ((job + sgx_ui_anim_frame) & 8U) ? PD10_SGX_PAT_STRIPES : PD10_SGX_PAT_CHECKER;
  *c0 = checker ? pal[wave] : pal[next];
  *c1 = checker ? pal[next] : 0x08410841U;
 }
}

static int sgx_ui_run_render(void) {
 int fd = SGX_UI_OPEN("/dev/dri/renderD128", O_RDWR | O_CLOEXEC);
 if (fd < 0) {
  sgx_ui_anim_active = 0;
  sgx_ui_errors++;
  snprintf(sgx_ui_status, sizeof sgx_ui_status,
           "SGX531 NIEDOSTĘPNE: brak /dev/dri/renderD128 (errno=%d)", errno);
  snprintf(sgx_ui_detail, sizeof sgx_ui_detail,
           "Błędy=%u • Sprawdź czy moduł pd10-sgx-probe i drm.ko są załadowane.", sgx_ui_errors);
  sgx_ui_write_log(sgx_ui_status, sgx_ui_detail);
  return 0;
 }

 struct drm_pd10_sgx_bo_create bo;
 memset(&bo, 0, sizeof bo);
 bo.size = SGX_UI_BYTES;
 if (SGX_UI_IOCTL(fd, DRM_IOCTL_PD10_SGX_BO_CREATE, &bo) != 0) {
  int err = errno;
  SGX_UI_CLOSE(fd);
  sgx_ui_anim_active = 0;
  sgx_ui_errors++;
  snprintf(sgx_ui_status, sizeof sgx_ui_status, "SGX531 FAIL: BO_CREATE errno=%d", err);
  snprintf(sgx_ui_detail, sizeof sgx_ui_detail, "Błędy=%u", sgx_ui_errors);
  sgx_ui_write_log(sgx_ui_status, sgx_ui_detail);
  return 0;
 }

 uint64_t t0 = sgx_ui_now_usec();
 unsigned irqs = 0, job;
 uint32_t last_bif = 0, last_fault = 0;
 int fail_errno = 0, failed = 0;

 for (job = 0; job < SGX_UI_SUBMITS; job++) {
  struct drm_pd10_sgx_submit sub;
  uint32_t pat = 0, c0 = 0, c1 = 0;
  sgx_ui_preset_row(sgx_ui_preset, job, &pat, &c0, &c1);
  memset(&sub, 0, sizeof sub);
  sub.out_handle = bo.handle;
  sub.out_offset = job * PD10_SGX_SUBMIT_MAX_DWORDS * 4U;
  sub.dword_count = PD10_SGX_SUBMIT_MAX_DWORDS;
  sub.pattern = pat;
  sub.color0 = c0;
  sub.color1 = c1;
  if (SGX_UI_IOCTL(fd, DRM_IOCTL_PD10_SGX_SUBMIT, &sub) != 0) {
   fail_errno = errno;
   last_bif = sub.bif_int_stat;
   last_fault = sub.bif_fault;
   failed = 1;
   break;
  }
  last_bif = sub.bif_int_stat;
  last_fault = sub.bif_fault;
  irqs += sub.irq_hits;
  if (sub.irq_hits == 0U || (sub.bif_int_stat & 0x3fffU) != 0U) {
   failed = 2;
   break;
  }
 }

 if (!failed) {
  struct drm_pd10_sgx_bo_read rd;
  memset(&rd, 0, sizeof rd);
  rd.handle = bo.handle;
  rd.offset = 0U;
  rd.size = SGX_UI_BYTES;
  rd.user_ptr = (uint64_t)(uintptr_t)sgx_ui_frame;
  if (SGX_UI_IOCTL(fd, DRM_IOCTL_PD10_SGX_BO_READ, &rd) != 0) {
   fail_errno = errno;
   failed = 3;
  }
 }

 struct sgx_ui_gem_close cl;
 memset(&cl, 0, sizeof cl);
 cl.handle = bo.handle;
 (void)SGX_UI_IOCTL(fd, SGX_UI_DRM_GEM_CLOSE, &cl);
 SGX_UI_CLOSE(fd);

 if (failed) {
  sgx_ui_anim_active = 0;
  sgx_ui_errors++;
  snprintf(sgx_ui_status, sizeof sgx_ui_status,
           "SGX531 FAIL (etap=%d job=%u/%u errno=%d)", failed, job, SGX_UI_SUBMITS, fail_errno);
  snprintf(sgx_ui_detail, sizeof sgx_ui_detail,
           "BIF=%08x/%08x IRQ=%u Błędy=%u", last_bif, last_fault, irqs, sgx_ui_errors);
  sgx_ui_write_log(sgx_ui_status, sgx_ui_detail);
  return 0;
 }

 uint64_t dt_us = sgx_ui_now_usec() - t0;
 unsigned ms = (unsigned)((dt_us + 500ULL) / 1000ULL);
 unsigned sps = dt_us > 0 ? (unsigned)((uint64_t)SGX_UI_SUBMITS * 1000000ULL / dt_us) : 0U;
 sgx_ui_have_frame = 1;
 sgx_ui_runs++;
 snprintf(sgx_ui_status, sizeof sgx_ui_status,
          "SGX531 PASS: SUBMIT %u/%u • %u ms (%u sub/s) • %s",
          SGX_UI_SUBMITS, SGX_UI_SUBMITS, ms, sps, sgx_ui_preset_name());
 snprintf(sgx_ui_detail, sizeof sgx_ui_detail,
          "VA=%08x@%08x BIF=%08x/%08x IRQ=%u Runs=%u Err=%u",
          bo.gpu_va, bo.dma_addr, last_bif, last_fault, irqs, sgx_ui_runs, sgx_ui_errors);
 sgx_ui_write_log(sgx_ui_status, sgx_ui_detail);
 return 1;
}

static void sgx_ui_open(void) {
 sgx_screen = 1;
 if (!sgx_ui_have_frame) (void)sgx_ui_run_render();
}

static int sgx_full;
static int sgx_ui_animating(void) {
 return sgx_screen && !sgx_full && sgx_ui_anim_active && (sgx_ui_preset % 4U) == 3U;
}

static int sgx_ui_tick(uint64_t now_ms, int allow) {
 if (!allow || !sgx_ui_animating()) return 0;
 if (now_ms < sgx_ui_anim_next_ms) return 0;
 sgx_ui_anim_frame++;
 sgx_ui_anim_next_ms = now_ms + 150ULL;
 return sgx_ui_run_render();
}

static void sgx_ui_run_mesa_demo(void) {
 const char *cands[3] = {
  "/run/pd10/ota/pd10-mesa-mini",
  "/var/lib/pd10-ota/active/pd10-mesa-mini",
  "/bin/pd10-mesa-mini"
 };
 const char *bin = NULL;
 for (int i = 0; i < 3; i++) {
  if (access(cands[i], X_OK) == 0) { bin = cands[i]; break; }
 }
 if (!bin) {
  snprintf(sgx_ui_status, sizeof sgx_ui_status, "Brak binarki pd10-mesa-mini");
  return;
 }
 pid_t pid = fork();
 if (pid == 0) {
  int fd = open("/run/pd10/mesa-mini.txt", O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
  if (fd >= 0) { dup2(fd, 1); dup2(fd, 2); close(fd); }
  setenv("LD_LIBRARY_PATH", "/run/pd10/ota/lib:/var/lib/pd10-ota/active/lib:/lib/pd10-mesa:/lib:/usr/lib", 1);
  setenv("MESA_LOADER_DRIVER_OVERRIDE", "sgx", 1);
  setenv("LIBGL_DRIVERS_PATH", "/run/pd10/mesa-dri:/run/pd10/ota/lib:/var/lib/pd10-ota/active/lib:/lib/pd10-mesa", 1);
  setenv("GBM_DRIVERS_PATH", "/run/pd10/mesa-dri:/run/pd10/ota/lib:/var/lib/pd10-ota/active/lib:/lib/pd10-mesa", 1);
  setenv("GBM_BACKENDS_PATH", "/run/pd10/ota/lib:/var/lib/pd10-ota/active/lib:/lib/pd10-mesa", 1);
  execl(bin, bin, (char *)NULL);
  _exit(127);
 }
 if (pid < 0) {
  snprintf(sgx_ui_status, sizeof sgx_ui_status, "fork() dla pd10-mesa-mini nie powiodl sie");
  return;
 }
 int st = 0;
 while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
 FILE *f = fopen("/run/pd10/mesa-mini.txt", "r");
 char line[128] = "", last[128] = "";
 if (f) {
  while (fgets(line, sizeof line, f)) {
   if (strstr(line, "MINI_MESA=")) snprintf(last, sizeof last, "%.120s", line);
  }
  fclose(f);
 }
 size_t n = strlen(last);
 while (n > 0 && (last[n - 1] == '\n' || last[n - 1] == '\r')) last[--n] = 0;
 if (last[0]) snprintf(sgx_ui_status, sizeof sgx_ui_status, "%.120s", last);
 else snprintf(sgx_ui_status, sizeof sgx_ui_status, "Demo Mesa zakonczone (rc=%d)", WIFEXITED(st) ? WEXITSTATUS(st) : -1);
}

static void sgx_ui_render(void) {
 if(sgx_full){
#ifdef PD10_GPU_DL_H
  if(gpu_dl_active()){
   static uint16_t sgx_wall_buf[W*H];
   static ino_t wall_ino;
   static time_t wall_mt;
   static uint32_t wall_gen;
   struct stat st;
   if(stat("/run/pd10/sgx-wall.rgb565",&st)==0){
    if(st.st_ino!=wall_ino||st.st_mtime!=wall_mt||!wall_gen){
     FILE *in=fopen("/run/pd10/sgx-wall.rgb565","rb");
     if(in){
      int ok=fread(sgx_wall_buf,sizeof(uint16_t),W*H,in)==W*H;
      fclose(in);
      if(ok){wall_ino=st.st_ino;wall_mt=st.st_mtime;wall_gen++;if(!wall_gen)wall_gen=1U;}
     }
    }
    if(wall_gen){
     gpu_dl_publish_image(GPU_IMG_HA_CAM,W,H,sgx_wall_buf,wall_gen);
     gpu_dl_image_clip(GPU_IMG_HA_CAM,0,0,W,H,0,0xffffffffU,0,0,W,H);
     return;
    }
   }
   sgx_full=0;
  } else
#endif
  {
   FILE *in=fopen("/run/pd10/sgx-wall.rgb565","rb");
   if(in){
    int ok=fread(pixels,sizeof(uint16_t),W*H,in)==W*H;
    fclose(in);
    if(ok)return;
   }
   sgx_full=0;
  }
 }
 uint16_t white = rgb(235, 246, 251), muted = rgb(157, 181, 198);
 uint16_t mint = rgb(120, 226, 188), warn = rgb(243, 181, 123);
 bento_sub_bg();
 text(32, 20, "PowerVR SGX531 GPU Live Render", 2, white);
 wifi_button(850, 18, 142, 48, "BACK", 0, 2);

 /* 512x256 (2x upscaled 256x128) GPU viewport box */
 const int vx = 32, vy = 84, vw = 512, vh = 256;
 rect(vx - 2, vy - 2, vw + 4, vh + 4, sgx_ui_have_frame ? mint : warn);
 if (sgx_ui_have_frame) {
#ifdef PD10_GPU_DL_H
  if (gpu_dl_active()) {
   uint32_t sgen = (uint32_t)((sgx_ui_runs << 16) ^ sgx_ui_anim_frame ^ (sgx_ui_preset << 8));
   if (!sgen) sgen = 1U;
   gpu_dl_publish_image(GPU_IMG_SGX_PREVIEW, SGX_UI_W, SGX_UI_H, sgx_ui_frame, sgen);
   gpu_dl_image_clip(GPU_IMG_SGX_PREVIEW, vx, vy, vw, vh, 0, 0xffffffffU, vx, vy, vx + vw, vy + vh);
  } else
#endif
  for (unsigned y = 0; y < SGX_UI_H; y++) {
   const uint16_t *src = sgx_ui_frame + y * SGX_UI_W;
   uint16_t *dst0 = pixels + (vy + (int)(y * 2U)) * W + vx;
   uint16_t *dst1 = dst0 + W;
   for (unsigned x = 0; x < SGX_UI_W; x++) {
    uint16_t p = src[x];
    dst0[x * 2U] = p;
    dst0[x * 2U + 1U] = p;
    dst1[x * 2U] = p;
    dst1[x * 2U + 1U] = p;
   }
  }
 } else {
  rect(vx, vy, vw, vh, rgb(18, 32, 48));
  text(vx + 64, vy + 116, "Brak klatki GPU - kliknij RENDERUJ", 1, warn);
 }

 wifi_button(576,310,202,42,"GPU 1024x600",0,1);
 wifi_button(790,310,202,42,"DEMO MESA 10s",1,1);
 /* Right control column */
 char pat_btn[48];
 snprintf(pat_btn, sizeof pat_btn, "WZOR: %s", sgx_ui_preset_name());
 wifi_button(576, 84, 416, 64, "RENDERUJ NA SGX531", 1, 1);
 wifi_button(576, 164, 416, 60, pat_btn, 0, 1);
 wifi_button(576, 240, 416, 60, "NASTEPNY WZOR + RENDER", 0, 1);

 text(32, 364, "Status potoku USSE -> BIF MMU -> GEM BO -> Nano Home", 1, mint);
 text_wrap_clip(32, 392, sgx_ui_status, 1, sgx_ui_errors ? warn : white, 92, 2, 32, 388, 992, 438);
 text_wrap_clip(32, 444, sgx_ui_detail, 1, muted, 92, 2, 32, 440, 992, 492);
 text(32, 520, "Render odbywa się bezpośrednio do bufora Nano Home (brak konfliktu o /dev/fb0).", 1, muted);
}

static void sgx_ui_touch(int x, int y) {
 if(sgx_full){sgx_full=0;return;}
 if(hit(x,y,576,310,202,42)){
  FILE *in=fopen("/run/pd10/sgx-wall.rgb565","rb");
  if(in){fclose(in);sgx_full=1;}
  else snprintf(sgx_ui_status,sizeof sgx_ui_status,"Brak klatki. Sprawdz sgx-stage8.txt");
  return;
 }
 if(hit(x,y,790,310,202,42)){
  sgx_ui_anim_active=0;
  sgx_ui_run_mesa_demo();
  return;
 }
 if (hit(x, y, 850, 18, 142, 48)) { sgx_screen = 0; sgx_ui_anim_active = 0; return; }
 if (hit(x, y, 576, 84, 416, 64)) {
  if ((sgx_ui_preset % 4U) == 3U) {
   sgx_ui_anim_active = 1;
   sgx_ui_anim_next_ms = sgx_ui_now_usec() / 1000ULL + 150ULL;
  }
  (void)sgx_ui_run_render();
  return;
 }
 if (hit(x, y, 576, 164, 416, 60)) {
  sgx_ui_preset = (sgx_ui_preset + 1U) % 4U;
  sgx_ui_anim_active = ((sgx_ui_preset % 4U) == 3U);
  sgx_ui_anim_next_ms = sgx_ui_now_usec() / 1000ULL + 150ULL;
  return;
 }
 if (hit(x, y, 576, 240, 416, 60)) {
  sgx_ui_preset = (sgx_ui_preset + 1U) % 4U;
  sgx_ui_anim_active = ((sgx_ui_preset % 4U) == 3U);
  sgx_ui_anim_next_ms = sgx_ui_now_usec() / 1000ULL + 150ULL;
  (void)sgx_ui_run_render();
  return;
 }
}

#endif
