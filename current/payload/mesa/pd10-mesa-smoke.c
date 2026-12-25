/* SPDX-License-Identifier: GPL-2.0-only */
/* Runtime probe for Mesa Gallium EGL/GLES2/GBM on PD10 eMMC SYSTEM.
 * Uses dlopen() so it builds cleanly on host and ARM without requiring
 * Mesa headers in the base recovery toolchain. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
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

static const char *safe_str(const unsigned char *s) {
 return s ? (const char *)s : "(null)";
}

int main(int argc, char **argv) {
 if (argc > 1 && !strcmp(argv[1], "--self-check")) {
  printf("MESA_SMOKE_SELF_CHECK=PASS\n");
  return 0;
 }
 const char *dev_path = (argc > 1) ? argv[1] : "/dev/dri/renderD128";
 void *gbm_lib = dlopen("libgbm.so.1", RTLD_NOW | RTLD_LOCAL);
 void *egl_lib = dlopen("libEGL.so.1", RTLD_NOW | RTLD_LOCAL);
 void *gl_lib  = dlopen("libGLESv2.so.2", RTLD_NOW | RTLD_LOCAL);
 printf("MESA_LIBS gbm=%d egl=%d gles2=%d\n", !!gbm_lib, !!egl_lib, !!gl_lib);
 if (!egl_lib || !gl_lib) {
  printf("MESA_SMOKE=ABSENT\n");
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

 if (!p_get_dpy || !p_init || !p_bind || !p_cfg || !p_ctx || !p_pbuf || !p_cur || !p_term || !p_glstr) {
  printf("MESA_SMOKE=FAIL REASON=missing-symbols\n");
  return 1;
 }

 int drm_fd = open(dev_path, O_RDWR | O_CLOEXEC);
 void *gbm_dev = (drm_fd >= 0 && p_gbm_create) ? p_gbm_create(drm_fd) : NULL;
 EGLDisplay dpy = p_get_dpy(gbm_dev ? gbm_dev : EGL_DEFAULT_DISPLAY);
 EGLint maj = 0, min = 0;
 if (dpy == EGL_NO_DISPLAY || !p_init(dpy, &maj, &min)) {
  printf("MESA_SMOKE=FAIL REASON=eglInitialize drm_fd=%d gbm=%d\n", drm_fd, !!gbm_dev);
  if (gbm_dev && p_gbm_destroy) p_gbm_destroy(gbm_dev);
  if (drm_fd >= 0) close(drm_fd);
  return 1;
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
  if (ctx != EGL_NO_CONTEXT && surf != EGL_NO_SURFACE && p_cur(dpy, surf, surf, ctx)) {
   printf("MESA_SMOKE=PASS EGL=%d.%d VENDOR=\"%s\" RENDERER=\"%s\" VERSION=\"%s\"\n",
          maj, min,
          safe_str(p_glstr(GL_VENDOR)),
          safe_str(p_glstr(GL_RENDERER)),
          safe_str(p_glstr(GL_VERSION)));
   ok = 1;
  }
 }
 if (!ok) printf("MESA_SMOKE=FAIL REASON=context-or-surface EGL=%d.%d\n", maj, min);
 p_term(dpy);
 if (gbm_dev && p_gbm_destroy) p_gbm_destroy(gbm_dev);
 if (drm_fd >= 0) close(drm_fd);
 dlclose(gl_lib);
 dlclose(egl_lib);
 if (gbm_lib) dlclose(gbm_lib);
 return ok ? 0 : 1;
}
