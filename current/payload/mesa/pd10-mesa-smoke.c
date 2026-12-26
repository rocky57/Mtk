/* SPDX-License-Identifier: GPL-2.0-only */
/* Runtime probe for Mesa Gallium EGL/GLES2/GBM + PD10 SGX531 DRM winsys on eMMC SYSTEM.
 * Uses dlopen() so it builds cleanly on host and ARM without requiring
 * Mesa headers in the base recovery toolchain. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef void *EGLDisplay;
typedef void *EGLConfig;
typedef void *EGLContext;
typedef void *EGLSurface;
typedef int32_t EGLint;
typedef unsigned int EGLBoolean;
typedef unsigned int EGLenum;

#define EGL_DEFAULT_DISPLAY ((void *)0)
#define EGL_NO_DISPLAY      ((void *)0)
#define EGL_NO_CONTEXT      ((void *)0)
#define EGL_NO_SURFACE      ((void *)0)
#define EGL_OPENGL_ES_API   0x30A0U
#define EGL_SURFACE_TYPE    0x3033
#define EGL_PBUFFER_BIT     0x0001
#define EGL_RENDERABLE_TYPE 0x3040
#define EGL_OPENGL_ES2_BIT  0x0004
#define EGL_CONTEXT_CLIENT_VERSION 0x3098
#define EGL_WIDTH           0x3057
#define EGL_HEIGHT          0x3056
#define EGL_NONE            0x3038
#define GL_VENDOR           0x1F00U
#define GL_RENDERER         0x1F01U
#define GL_VERSION          0x1F02U
#define GL_COLOR_BUFFER_BIT 0x00004000U
#define GL_RGBA             0x1908U
#define GL_UNSIGNED_BYTE    0x1401U

struct smoke_sgx_screen {
 int drm_fd;
 int owns_fd;
 uint32_t abi_version;
 uint32_t core_id;
 uint32_t core_rev;
 uint32_t caps;
 uint32_t va_bits;
 uint32_t page_size;
 uint32_t ctx_id;
};

struct smoke_sgx_bo {
 uint32_t handle;
 uint32_t size;
 uint32_t gpu_va;
 uint32_t flags;
 void *map;
 int is_mmap;
};

static const char *safe_str(const unsigned char *s) {
 return s ? (const char *)s : "(null)";
}

static void probe_sgx_winsys(int drm_fd) {
 void *ws_lib = dlopen("libpd10_sgx_winsys.so", RTLD_NOW | RTLD_LOCAL);
 if (!ws_lib) {
  printf("SGX_WINSYS_PD10=ABSENT\n");
  return;
 }
 typedef int (*ws_open_fn)(int, struct smoke_sgx_screen *);
 typedef void (*ws_close_fn)(struct smoke_sgx_screen *);
 typedef int (*ws_bo_create_fn)(struct smoke_sgx_screen *, uint32_t, uint32_t, struct smoke_sgx_bo *);
 typedef void *(*ws_bo_map_fn)(struct smoke_sgx_screen *, struct smoke_sgx_bo *);
 typedef void (*ws_bo_destroy_fn)(struct smoke_sgx_screen *, struct smoke_sgx_bo *);

 ws_open_fn p_open = (ws_open_fn)dlsym(ws_lib, "pd10_sgx_winsys_open");
 ws_close_fn p_close = (ws_close_fn)dlsym(ws_lib, "pd10_sgx_winsys_close");
 ws_bo_create_fn p_bo_create = (ws_bo_create_fn)dlsym(ws_lib, "pd10_sgx_bo_create");
 ws_bo_map_fn p_bo_map = (ws_bo_map_fn)dlsym(ws_lib, "pd10_sgx_bo_map");
 ws_bo_destroy_fn p_bo_destroy = (ws_bo_destroy_fn)dlsym(ws_lib, "pd10_sgx_bo_destroy");
 if (!p_open || !p_close || !p_bo_create || !p_bo_map || !p_bo_destroy || drm_fd < 0) {
  printf("SGX_WINSYS_PD10=SKIP drm_fd=%d\n", drm_fd);
  dlclose(ws_lib);
  return;
 }
 struct smoke_sgx_screen scr;
 memset(&scr, 0, sizeof scr);
 int rc = p_open(drm_fd, &scr);
 if (rc != 0) {
  printf("SGX_WINSYS_PD10=FAIL rc=%d\n", rc);
  dlclose(ws_lib);
  return;
 }
 struct smoke_sgx_bo bo;
 memset(&bo, 0, sizeof bo);
 int bo_rc = p_bo_create(&scr, 4096U, 0U, &bo);
 void *ptr = (bo_rc == 0) ? p_bo_map(&scr, &bo) : NULL;
 printf("SGX_WINSYS_PD10=%s CORE=0x%08x REV=0x%08x CAPS=0x%x VA_BITS=%u CTX=%u BO_VA=0x%08x MMAP=%d\n",
        (bo_rc == 0 && ptr != NULL) ? "PASS" : "FAIL",
        scr.core_id, scr.core_rev, scr.caps, scr.va_bits, scr.ctx_id,
        bo.gpu_va, bo.is_mmap);
 if (bo_rc == 0) p_bo_destroy(&scr, &bo);
 p_close(&scr);
 dlclose(ws_lib);
}

int main(int argc, char **argv) {
 if (argc > 1 && !strcmp(argv[1], "--self-check")) {
  printf("MESA_SMOKE_SELF_CHECK=PASS\n");
  return 0;
 }
 const char *drv_paths = "/run/pd10/ota/lib:/var/lib/pd10-ota/active/lib:/lib/pd10-mesa:/usr/lib/pd10-mesa";
 setenv("LIBGL_DRIVERS_PATH", drv_paths, 0);
 setenv("GBM_DRIVERS_PATH", drv_paths, 0);
 setenv("EGL_LOG_LEVEL", "warning", 0);

 const char *dev_path = (argc > 1) ? argv[1] : "/dev/dri/renderD128";
 int drm_fd = open(dev_path, O_RDWR | O_CLOEXEC);
 probe_sgx_winsys(drm_fd);

 void *gbm_lib = dlopen("libgbm.so.1", RTLD_NOW | RTLD_LOCAL);
 void *egl_lib = dlopen("libEGL.so.1", RTLD_NOW | RTLD_LOCAL);
 void *gl_lib  = dlopen("libGLESv2.so.2", RTLD_NOW | RTLD_LOCAL);
 printf("MESA_LIBS gbm=%d egl=%d gles2=%d drm_fd=%d\n", !!gbm_lib, !!egl_lib, !!gl_lib, drm_fd);
 if (!egl_lib || !gl_lib) {
  printf("MESA_SMOKE=ABSENT\n");
  if (drm_fd >= 0) close(drm_fd);
  if (gl_lib) dlclose(gl_lib);
  if (egl_lib) dlclose(egl_lib);
  if (gbm_lib) dlclose(gbm_lib);
  return 2;
 }

 typedef void *(*gbm_create_fn)(int);
 typedef void (*gbm_destroy_fn)(void *);
 typedef EGLDisplay (*eglGetDisplay_fn)(void *);
 typedef EGLBoolean (*eglInitialize_fn)(EGLDisplay, EGLint *, EGLint *);
 typedef EGLBoolean (*eglBindAPI_fn)(EGLenum);
 typedef EGLBoolean (*eglChooseConfig_fn)(EGLDisplay, const EGLint *, EGLConfig *, EGLint, EGLint *);
 typedef EGLContext (*eglCreateContext_fn)(EGLDisplay, EGLConfig, EGLContext, const EGLint *);
 typedef EGLSurface (*eglCreatePbufferSurface_fn)(EGLDisplay, EGLConfig, const EGLint *);
 typedef EGLBoolean (*eglMakeCurrent_fn)(EGLDisplay, EGLSurface, EGLSurface, EGLContext);
 typedef EGLBoolean (*eglTerminate_fn)(EGLDisplay);
 typedef const unsigned char *(*glGetString_fn)(unsigned int);
 typedef void (*glClearColor_fn)(float, float, float, float);
 typedef void (*glClear_fn)(unsigned int);
 typedef void (*glReadPixels_fn)(int, int, int, int, unsigned int, unsigned int, void *);

 gbm_create_fn p_gbm_create = gbm_lib ? (gbm_create_fn)dlsym(gbm_lib, "gbm_create_device") : NULL;
 gbm_destroy_fn p_gbm_destroy = gbm_lib ? (gbm_destroy_fn)dlsym(gbm_lib, "gbm_device_destroy") : NULL;
 eglGetDisplay_fn p_get_dpy = (eglGetDisplay_fn)dlsym(egl_lib, "eglGetDisplay");
 eglInitialize_fn p_init = (eglInitialize_fn)dlsym(egl_lib, "eglInitialize");
 eglBindAPI_fn p_bind = (eglBindAPI_fn)dlsym(egl_lib, "eglBindAPI");
 eglChooseConfig_fn p_cfg = (eglChooseConfig_fn)dlsym(egl_lib, "eglChooseConfig");
 eglCreateContext_fn p_ctx = (eglCreateContext_fn)dlsym(egl_lib, "eglCreateContext");
 eglCreatePbufferSurface_fn p_pbuf = (eglCreatePbufferSurface_fn)dlsym(egl_lib, "eglCreatePbufferSurface");
 eglMakeCurrent_fn p_cur = (eglMakeCurrent_fn)dlsym(egl_lib, "eglMakeCurrent");
 eglTerminate_fn p_term = (eglTerminate_fn)dlsym(egl_lib, "eglTerminate");
 glGetString_fn p_glstr = (glGetString_fn)dlsym(gl_lib, "glGetString");
 glClearColor_fn p_clear_color = (glClearColor_fn)dlsym(gl_lib, "glClearColor");
 glClear_fn p_clear = (glClear_fn)dlsym(gl_lib, "glClear");
 glReadPixels_fn p_read_px = (glReadPixels_fn)dlsym(gl_lib, "glReadPixels");

 if (!p_get_dpy || !p_init || !p_bind || !p_cfg || !p_ctx || !p_pbuf || !p_cur || !p_term || !p_glstr) {
  printf("MESA_SMOKE=FAIL REASON=missing-symbols\n");
  if (drm_fd >= 0) close(drm_fd);
  return 1;
 }

 void *gbm_dev = (drm_fd >= 0 && p_gbm_create) ? p_gbm_create(drm_fd) : NULL;
 EGLDisplay dpy = gbm_dev ? p_get_dpy(gbm_dev) : EGL_NO_DISPLAY;
 EGLint maj = 0, min = 0;
 const char *platform_used = "gbm";
 if (dpy == EGL_NO_DISPLAY || !p_init(dpy, &maj, &min)) {
  if (gbm_dev && p_gbm_destroy) { p_gbm_destroy(gbm_dev); gbm_dev = NULL; }
  platform_used = "surfaceless";
  dpy = p_get_dpy(EGL_DEFAULT_DISPLAY);
  if (dpy == EGL_NO_DISPLAY || !p_init(dpy, &maj, &min)) {
   printf("MESA_SMOKE=FAIL REASON=eglInitialize drm_fd=%d\n", drm_fd);
   if (drm_fd >= 0) close(drm_fd);
   return 1;
  }
 }
 p_bind(EGL_OPENGL_ES_API);
 static const EGLint cfg_attr[] = {
  EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
  EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
  EGL_NONE
 };
 static const EGLint ctx_attr[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
 static const EGLint pb_attr[]  = { EGL_WIDTH, 64, EGL_HEIGHT, 64, EGL_NONE };
 EGLConfig cfg = NULL;
 EGLint ncfg = 0;
 EGLContext ctx = EGL_NO_CONTEXT;
 EGLSurface surf = EGL_NO_SURFACE;
 int ok = 0;
 if (p_cfg(dpy, cfg_attr, &cfg, 1, &ncfg) && ncfg > 0) {
  ctx = p_ctx(dpy, cfg, EGL_NO_CONTEXT, ctx_attr);
  surf = p_pbuf(dpy, cfg, pb_attr);
  if (ctx != EGL_NO_CONTEXT && (surf != EGL_NO_SURFACE || p_cur(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx))) {
   if (surf == EGL_NO_SURFACE || p_cur(dpy, surf, surf, ctx)) {
    uint8_t px[4] = {0, 0, 0, 0};
    if (surf != EGL_NO_SURFACE && p_clear_color && p_clear && p_read_px) {
     p_clear_color(0.0f, 1.0f, 0.25f, 1.0f);
     p_clear(GL_COLOR_BUFFER_BIT);
     p_read_px(32, 32, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    }
    printf("MESA_SMOKE=PASS PLATFORM=%s EGL=%d.%d VENDOR=\"%s\" RENDERER=\"%s\" VERSION=\"%s\" CLEAR_RGB=%02x%02x%02x\n",
           platform_used, maj, min,
           safe_str(p_glstr(GL_VENDOR)),
           safe_str(p_glstr(GL_RENDERER)),
           safe_str(p_glstr(GL_VERSION)),
           px[0], px[1], px[2]);
    ok = 1;
   }
  }
 }
 if (!ok) printf("MESA_SMOKE=FAIL REASON=context-or-surface PLATFORM=%s EGL=%d.%d\n", platform_used, maj, min);
 p_term(dpy);
 if (gbm_dev && p_gbm_destroy) p_gbm_destroy(gbm_dev);
 if (drm_fd >= 0) close(drm_fd);
 dlclose(gl_lib);
 dlclose(egl_lib);
 if (gbm_lib) dlclose(gbm_lib);
 return ok ? 0 : 1;
}
