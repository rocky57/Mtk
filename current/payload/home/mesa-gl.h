/* SPDX-License-Identifier: GPL-2.0-only */
/* Optional Mesa GBM + EGL + GLES2 backend for nano-home (loaded via dlopen).
 * Supports zero-copy RGB565 GBM/PRIME scanout, bilinear GLES2 textured surfaces,
 * rounded-rect gradient + drop-shadow fragment shaders, and a GPU font atlas.
 * Falls back cleanly to CPU/KMS/DPI_DMA when Mesa or /dev/dri/renderD128 is absent. */
#ifndef PD10_MESA_GL_H
#define PD10_MESA_GL_H

#include <dlfcn.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef void *mesa_egl_display_t;
typedef void *mesa_egl_config_t;
typedef void *mesa_egl_context_t;
typedef void *mesa_egl_surface_t;
typedef unsigned int mesa_gl_uint_t;
typedef int mesa_gl_int_t;

#define MESA_GBM_FORMAT_RGB565   0x36314752U
#define MESA_GBM_FORMAT_XRGB8888 0x34325258U
#define MESA_GBM_BO_USE_SCANOUT   (1U << 0)
#define MESA_GBM_BO_USE_RENDERING (1U << 2)
#define MESA_UI_TEX_SLOTS 2

struct mesa_gl_state {
 int ready;
 int drm_fd;
 int width;
 int height;
 int scanout_rgb565;
 uint32_t gbm_format;
 void *lib_gbm;
 void *lib_egl;
 void *lib_gles;
 void *gbm_dev;
 void *gbm_surf;
 void *gbm_prev_bo;
 void *gbm_cur_bo;
 mesa_egl_display_t egl_dpy;
 mesa_egl_context_t egl_ctx;
 mesa_egl_surface_t egl_surf;

 /* Shader programs: solid rect, bilinear texture+tint, rounded-rect gradient, shadow */
 mesa_gl_uint_t prog_rect;
 mesa_gl_int_t loc_rect;
 mesa_gl_int_t loc_color;

 mesa_gl_uint_t prog_tex;
 mesa_gl_int_t loc_tex_rect;
 mesa_gl_int_t loc_tex_uv;
 mesa_gl_int_t loc_tex_tint;
 mesa_gl_int_t loc_tex_samp;

 mesa_gl_uint_t prog_grad;
 mesa_gl_int_t loc_grad_rect;
 mesa_gl_int_t loc_grad_top;
 mesa_gl_int_t loc_grad_bot;
 mesa_gl_int_t loc_grad_brd;
 mesa_gl_int_t loc_grad_params;

 mesa_gl_uint_t prog_shadow;
 mesa_gl_int_t loc_shad_rect;
 mesa_gl_int_t loc_shad_color;
 mesa_gl_int_t loc_shad_params;

 /* Dual full-screen RGB565 surface textures (current + outgoing desktop) + font atlas */
 mesa_gl_uint_t ui_tex[MESA_UI_TEX_SLOTS];
 int ui_tex_w[MESA_UI_TEX_SLOTS];
 int ui_tex_h[MESA_UI_TEX_SLOTS];
 uint32_t ui_tex_hash[MESA_UI_TEX_SLOTS];

 mesa_gl_uint_t ui_font_tex;
 int font_atlas_ready;
 char renderer[96];

 void *(*gbm_create_device)(int fd);
 void (*gbm_device_destroy)(void *dev);
 void *(*gbm_surface_create)(void *dev, uint32_t w, uint32_t h, uint32_t fmt, uint32_t flags);
 void (*gbm_surface_destroy)(void *surf);
 void *(*gbm_surface_lock_front_buffer)(void *surf);
 void (*gbm_surface_release_buffer)(void *surf, void *bo);
 int (*gbm_bo_get_fd)(void *bo);
 uint32_t (*gbm_bo_get_stride)(void *bo);
 uint32_t (*gbm_bo_get_format)(void *bo);

 mesa_egl_display_t (*eglGetDisplay)(void *native_display);
 int (*eglInitialize)(mesa_egl_display_t dpy, int *maj, int *min);
 int (*eglBindAPI)(unsigned int api);
 int (*eglGetError)(void);
 int (*eglChooseConfig)(mesa_egl_display_t dpy, const int *attrib, mesa_egl_config_t *configs, int size, int *num);
 mesa_egl_context_t (*eglCreateContext)(mesa_egl_display_t dpy, mesa_egl_config_t cfg, mesa_egl_context_t share, const int *attrib);
 mesa_egl_surface_t (*eglCreateWindowSurface)(mesa_egl_display_t dpy, mesa_egl_config_t cfg, void *win, const int *attrib);
 int (*eglMakeCurrent)(mesa_egl_display_t dpy, mesa_egl_surface_t draw, mesa_egl_surface_t read, mesa_egl_context_t ctx);
 int (*eglSwapBuffers)(mesa_egl_display_t dpy, mesa_egl_surface_t surf);
 int (*eglTerminate)(mesa_egl_display_t dpy);

 const unsigned char *(*glGetString)(unsigned int name);
 void (*glViewport)(int x, int y, int w, int h);
 void (*glClearColor)(float r, float g, float b, float a);
 void (*glClear)(unsigned int mask);
 mesa_gl_uint_t (*glCreateShader)(unsigned int type);
 void (*glShaderSource)(mesa_gl_uint_t shader, int count, const char **str, const int *len);
 void (*glCompileShader)(mesa_gl_uint_t shader);
 void (*glGetShaderiv)(mesa_gl_uint_t shader, unsigned int pname, mesa_gl_int_t *params);
 void (*glDeleteShader)(mesa_gl_uint_t shader);
 mesa_gl_uint_t (*glCreateProgram)(void);
 void (*glAttachShader)(mesa_gl_uint_t prog, mesa_gl_uint_t shader);
 void (*glLinkProgram)(mesa_gl_uint_t prog);
 void (*glGetProgramiv)(mesa_gl_uint_t prog, unsigned int pname, mesa_gl_int_t *params);
 void (*glDeleteProgram)(mesa_gl_uint_t prog);
 void (*glUseProgram)(mesa_gl_uint_t prog);
 mesa_gl_int_t (*glGetUniformLocation)(mesa_gl_uint_t prog, const char *name);
 void (*glUniform4f)(mesa_gl_int_t loc, float x, float y, float z, float w);
 void (*glEnableVertexAttribArray)(mesa_gl_uint_t idx);
 void (*glVertexAttribPointer)(mesa_gl_uint_t idx, int size, unsigned int type, unsigned char norm, int stride, const void *ptr);
 void (*glDrawArrays)(unsigned int mode, int first, int count);
 void (*glGenTextures)(int n, mesa_gl_uint_t *tex);
 void (*glBindTexture)(unsigned int target, mesa_gl_uint_t tex);
 void (*glTexParameteri)(unsigned int target, unsigned int pname, int param);
 void (*glPixelStorei)(unsigned int pname, int param);
 void (*glTexImage2D)(unsigned int target, int level, int ifmt, int w, int h, int border, unsigned int fmt, unsigned int type, const void *data);
 void (*glTexSubImage2D)(unsigned int target, int level, int xoff, int yoff, int w, int h, unsigned int fmt, unsigned int type, const void *data);
 void (*glActiveTexture)(unsigned int tex);
 void (*glUniform1i)(mesa_gl_int_t loc, int v);
 void (*glReadPixels)(int x, int y, int w, int h, unsigned int fmt, unsigned int type, void *data);
 void (*glEnable)(unsigned int cap);
 void (*glDisable)(unsigned int cap);
 void (*glBlendFunc)(unsigned int sfactor, unsigned int dfactor);
};

static struct mesa_gl_state g_mesa_gl = { .drm_fd = -1 };

static void mesa_gl_shutdown(void)
{
 if (g_mesa_gl.gbm_surf && g_mesa_gl.gbm_surface_release_buffer) {
  if (g_mesa_gl.gbm_cur_bo)
   g_mesa_gl.gbm_surface_release_buffer(g_mesa_gl.gbm_surf, g_mesa_gl.gbm_cur_bo);
  if (g_mesa_gl.gbm_prev_bo)
   g_mesa_gl.gbm_surface_release_buffer(g_mesa_gl.gbm_surf, g_mesa_gl.gbm_prev_bo);
 }
 if (g_mesa_gl.egl_dpy && g_mesa_gl.eglTerminate)
  g_mesa_gl.eglTerminate(g_mesa_gl.egl_dpy);
 if (g_mesa_gl.gbm_surf && g_mesa_gl.gbm_surface_destroy)
  g_mesa_gl.gbm_surface_destroy(g_mesa_gl.gbm_surf);
 if (g_mesa_gl.gbm_dev && g_mesa_gl.gbm_device_destroy)
  g_mesa_gl.gbm_device_destroy(g_mesa_gl.gbm_dev);
 if (g_mesa_gl.drm_fd >= 0) close(g_mesa_gl.drm_fd);
 if (g_mesa_gl.lib_gles) dlclose(g_mesa_gl.lib_gles);
 if (g_mesa_gl.lib_egl) dlclose(g_mesa_gl.lib_egl);
 if (g_mesa_gl.lib_gbm) dlclose(g_mesa_gl.lib_gbm);
 memset(&g_mesa_gl, 0, sizeof(g_mesa_gl));
 g_mesa_gl.drm_fd = -1;
}

static mesa_gl_uint_t mesa_gl_build_prog(const char *vs_src, const char *fs_src)
{
 mesa_gl_uint_t vs = g_mesa_gl.glCreateShader(0x8B31); /* GL_VERTEX_SHADER */
 mesa_gl_uint_t fs = g_mesa_gl.glCreateShader(0x8B30); /* GL_FRAGMENT_SHADER */
 mesa_gl_int_t ok = 1;
 g_mesa_gl.glShaderSource(vs, 1, &vs_src, NULL);
 g_mesa_gl.glCompileShader(vs);
 if (g_mesa_gl.glGetShaderiv) {
  g_mesa_gl.glGetShaderiv(vs, 0x8B81 /* GL_COMPILE_STATUS */, &ok);
  if (!ok) {
   if (g_mesa_gl.glDeleteShader) { g_mesa_gl.glDeleteShader(vs); g_mesa_gl.glDeleteShader(fs); }
   return 0;
  }
 }
 g_mesa_gl.glShaderSource(fs, 1, &fs_src, NULL);
 g_mesa_gl.glCompileShader(fs);
 if (g_mesa_gl.glGetShaderiv) {
  g_mesa_gl.glGetShaderiv(fs, 0x8B81, &ok);
  if (!ok) {
   if (g_mesa_gl.glDeleteShader) { g_mesa_gl.glDeleteShader(vs); g_mesa_gl.glDeleteShader(fs); }
   return 0;
  }
 }
 mesa_gl_uint_t prog = g_mesa_gl.glCreateProgram();
 g_mesa_gl.glAttachShader(prog, vs);
 g_mesa_gl.glAttachShader(prog, fs);
 g_mesa_gl.glLinkProgram(prog);
 if (g_mesa_gl.glDeleteShader) { g_mesa_gl.glDeleteShader(vs); g_mesa_gl.glDeleteShader(fs); }
 if (g_mesa_gl.glGetProgramiv) {
  g_mesa_gl.glGetProgramiv(prog, 0x8B82 /* GL_LINK_STATUS */, &ok);
  if (!ok) {
   if (g_mesa_gl.glDeleteProgram) g_mesa_gl.glDeleteProgram(prog);
   return 0;
  }
 }
 return prog;
}

static int mesa_gl_init(int width, int height)
{
 if (g_mesa_gl.ready) return 0;
 g_mesa_gl.drm_fd = open("/dev/dri/renderD128", O_RDWR | O_CLOEXEC);
 if (g_mesa_gl.drm_fd < 0) {
  fprintf(stderr, "[mesa-gl] open renderD128 failed\n");
  return -1;
 }

 g_mesa_gl.lib_gbm = dlopen("libgbm.so.1", RTLD_NOW | RTLD_LOCAL);
 g_mesa_gl.lib_egl = dlopen("libEGL.so.1", RTLD_NOW | RTLD_LOCAL);
 g_mesa_gl.lib_gles = dlopen("libGLESv2.so.2", RTLD_NOW | RTLD_LOCAL);
 if (!g_mesa_gl.lib_gbm || !g_mesa_gl.lib_egl || !g_mesa_gl.lib_gles) {
  fprintf(stderr, "[mesa-gl] dlopen failed gbm=%p egl=%p gles=%p (%s)\n",
          g_mesa_gl.lib_gbm, g_mesa_gl.lib_egl, g_mesa_gl.lib_gles, dlerror());
  mesa_gl_shutdown();
  return -1;
 }

 g_mesa_gl.gbm_create_device = dlsym(g_mesa_gl.lib_gbm, "gbm_create_device");
 g_mesa_gl.gbm_device_destroy = dlsym(g_mesa_gl.lib_gbm, "gbm_device_destroy");
 g_mesa_gl.gbm_surface_create = dlsym(g_mesa_gl.lib_gbm, "gbm_surface_create");
 g_mesa_gl.gbm_surface_destroy = dlsym(g_mesa_gl.lib_gbm, "gbm_surface_destroy");
 g_mesa_gl.gbm_surface_lock_front_buffer = dlsym(g_mesa_gl.lib_gbm, "gbm_surface_lock_front_buffer");
 g_mesa_gl.gbm_surface_release_buffer = dlsym(g_mesa_gl.lib_gbm, "gbm_surface_release_buffer");
 g_mesa_gl.gbm_bo_get_fd = dlsym(g_mesa_gl.lib_gbm, "gbm_bo_get_fd");
 g_mesa_gl.gbm_bo_get_stride = dlsym(g_mesa_gl.lib_gbm, "gbm_bo_get_stride");
 g_mesa_gl.gbm_bo_get_format = dlsym(g_mesa_gl.lib_gbm, "gbm_bo_get_format");

 g_mesa_gl.eglGetDisplay = dlsym(g_mesa_gl.lib_egl, "eglGetDisplay");
 g_mesa_gl.eglInitialize = dlsym(g_mesa_gl.lib_egl, "eglInitialize");
 g_mesa_gl.eglBindAPI = dlsym(g_mesa_gl.lib_egl, "eglBindAPI");
 g_mesa_gl.eglGetError = dlsym(g_mesa_gl.lib_egl, "eglGetError");
 g_mesa_gl.eglChooseConfig = dlsym(g_mesa_gl.lib_egl, "eglChooseConfig");
 g_mesa_gl.eglCreateContext = dlsym(g_mesa_gl.lib_egl, "eglCreateContext");
 g_mesa_gl.eglCreateWindowSurface = dlsym(g_mesa_gl.lib_egl, "eglCreateWindowSurface");
 g_mesa_gl.eglMakeCurrent = dlsym(g_mesa_gl.lib_egl, "eglMakeCurrent");
 g_mesa_gl.eglSwapBuffers = dlsym(g_mesa_gl.lib_egl, "eglSwapBuffers");
 g_mesa_gl.eglTerminate = dlsym(g_mesa_gl.lib_egl, "eglTerminate");

 g_mesa_gl.glGetString = dlsym(g_mesa_gl.lib_gles, "glGetString");
 g_mesa_gl.glViewport = dlsym(g_mesa_gl.lib_gles, "glViewport");
 g_mesa_gl.glClearColor = dlsym(g_mesa_gl.lib_gles, "glClearColor");
 g_mesa_gl.glClear = dlsym(g_mesa_gl.lib_gles, "glClear");
 g_mesa_gl.glCreateShader = dlsym(g_mesa_gl.lib_gles, "glCreateShader");
 g_mesa_gl.glShaderSource = dlsym(g_mesa_gl.lib_gles, "glShaderSource");
 g_mesa_gl.glCompileShader = dlsym(g_mesa_gl.lib_gles, "glCompileShader");
 g_mesa_gl.glGetShaderiv = dlsym(g_mesa_gl.lib_gles, "glGetShaderiv");
 g_mesa_gl.glDeleteShader = dlsym(g_mesa_gl.lib_gles, "glDeleteShader");
 g_mesa_gl.glCreateProgram = dlsym(g_mesa_gl.lib_gles, "glCreateProgram");
 g_mesa_gl.glAttachShader = dlsym(g_mesa_gl.lib_gles, "glAttachShader");
 g_mesa_gl.glLinkProgram = dlsym(g_mesa_gl.lib_gles, "glLinkProgram");
 g_mesa_gl.glGetProgramiv = dlsym(g_mesa_gl.lib_gles, "glGetProgramiv");
 g_mesa_gl.glDeleteProgram = dlsym(g_mesa_gl.lib_gles, "glDeleteProgram");
 g_mesa_gl.glUseProgram = dlsym(g_mesa_gl.lib_gles, "glUseProgram");
 g_mesa_gl.glGetUniformLocation = dlsym(g_mesa_gl.lib_gles, "glGetUniformLocation");
 g_mesa_gl.glUniform4f = dlsym(g_mesa_gl.lib_gles, "glUniform4f");
 g_mesa_gl.glEnableVertexAttribArray = dlsym(g_mesa_gl.lib_gles, "glEnableVertexAttribArray");
 g_mesa_gl.glVertexAttribPointer = dlsym(g_mesa_gl.lib_gles, "glVertexAttribPointer");
 g_mesa_gl.glDrawArrays = dlsym(g_mesa_gl.lib_gles, "glDrawArrays");
 g_mesa_gl.glGenTextures = dlsym(g_mesa_gl.lib_gles, "glGenTextures");
 g_mesa_gl.glBindTexture = dlsym(g_mesa_gl.lib_gles, "glBindTexture");
 g_mesa_gl.glTexParameteri = dlsym(g_mesa_gl.lib_gles, "glTexParameteri");
 g_mesa_gl.glPixelStorei = dlsym(g_mesa_gl.lib_gles, "glPixelStorei");
 g_mesa_gl.glTexImage2D = dlsym(g_mesa_gl.lib_gles, "glTexImage2D");
 g_mesa_gl.glTexSubImage2D = dlsym(g_mesa_gl.lib_gles, "glTexSubImage2D");
 g_mesa_gl.glActiveTexture = dlsym(g_mesa_gl.lib_gles, "glActiveTexture");
 g_mesa_gl.glUniform1i = dlsym(g_mesa_gl.lib_gles, "glUniform1i");
 g_mesa_gl.glReadPixels = dlsym(g_mesa_gl.lib_gles, "glReadPixels");
 g_mesa_gl.glEnable = dlsym(g_mesa_gl.lib_gles, "glEnable");
 g_mesa_gl.glDisable = dlsym(g_mesa_gl.lib_gles, "glDisable");
 g_mesa_gl.glBlendFunc = dlsym(g_mesa_gl.lib_gles, "glBlendFunc");

 if (!g_mesa_gl.gbm_create_device || !g_mesa_gl.eglGetDisplay ||
     !g_mesa_gl.eglInitialize || !g_mesa_gl.eglCreateContext ||
     !g_mesa_gl.glCreateShader || !g_mesa_gl.glDrawArrays) {
  mesa_gl_shutdown();
  return -1;
 }

 g_mesa_gl.gbm_dev = g_mesa_gl.gbm_create_device(g_mesa_gl.drm_fd);
 if (!g_mesa_gl.gbm_dev) { fprintf(stderr, "[mesa-gl] gbm_create_device failed\n"); fflush(stderr); mesa_gl_shutdown(); return -1; }
 fprintf(stderr, "[mesa-gl] step=gbm_ok\n"); fflush(stderr);

 g_mesa_gl.egl_dpy = g_mesa_gl.eglGetDisplay(g_mesa_gl.gbm_dev);
 if (!g_mesa_gl.egl_dpy || !g_mesa_gl.eglInitialize(g_mesa_gl.egl_dpy, NULL, NULL)) {
  fprintf(stderr, "[mesa-gl] eglInitialize failed\n"); fflush(stderr);
  mesa_gl_shutdown();
  return -1;
 }
 fprintf(stderr, "[mesa-gl] step=egl_init_ok\n"); fflush(stderr);
 g_mesa_gl.eglBindAPI(0x30A0); /* EGL_OPENGL_ES_API */

 const int ctx_attr[] = { 0x3098, 2, 0x3038 }; /* EGL_CONTEXT_CLIENT_VERSION = 2 */
 mesa_egl_config_t cfg = NULL;
 int ncfg = 0;

 /* Prefer native RGB565 scanout surface (zero-copy PRIME -> DRM KMS on MT6575 DPI). */
 const int cfg_565[] = {
  0x3033, 4, /* EGL_SURFACE_TYPE = EGL_WINDOW_BIT */
  0x3040, 4, /* EGL_RENDERABLE_TYPE = EGL_OPENGL_ES2_BIT */
  0x3024, 5, /* EGL_RED_SIZE = 5 */
  0x3023, 6, /* EGL_GREEN_SIZE = 6 */
  0x3022, 5, /* EGL_BLUE_SIZE = 5 */
  0x3021, 0, /* EGL_ALPHA_SIZE = 0 */
  0x3038
 };
 if (g_mesa_gl.gbm_surface_lock_front_buffer && g_mesa_gl.gbm_bo_get_fd &&
     g_mesa_gl.eglChooseConfig(g_mesa_gl.egl_dpy, cfg_565, &cfg, 1, &ncfg) && ncfg >= 1) {
  void *s565 = g_mesa_gl.gbm_surface_create(g_mesa_gl.gbm_dev,
                                            (uint32_t)width, (uint32_t)height,
                                            MESA_GBM_FORMAT_RGB565,
                                            MESA_GBM_BO_USE_SCANOUT | MESA_GBM_BO_USE_RENDERING);
  if (s565) {
   mesa_egl_context_t c565 = g_mesa_gl.eglCreateContext(g_mesa_gl.egl_dpy, cfg, NULL, ctx_attr);
   mesa_egl_surface_t w565 = c565 ? g_mesa_gl.eglCreateWindowSurface(g_mesa_gl.egl_dpy, cfg, s565, NULL) : NULL;
   if (c565 && w565 && g_mesa_gl.eglMakeCurrent(g_mesa_gl.egl_dpy, w565, w565, c565)) {
    g_mesa_gl.gbm_surf = s565;
    g_mesa_gl.egl_ctx = c565;
    g_mesa_gl.egl_surf = w565;
    g_mesa_gl.gbm_format = MESA_GBM_FORMAT_RGB565;
    g_mesa_gl.scanout_rgb565 = 1;
    fprintf(stderr, "[mesa-gl] step=scanout_rgb565_ok %dx%d\n", width, height); fflush(stderr);
   } else {
    g_mesa_gl.gbm_surface_destroy(s565);
   }
  }
 }

 /* Fallback to XRGB8888 rendering surface if RGB565 scanout config is unavailable. */
 if (!g_mesa_gl.egl_surf) {
  const int cfg_attr[] = {
   0x3033, 4, /* EGL_SURFACE_TYPE = EGL_WINDOW_BIT */
   0x3040, 4, /* EGL_RENDERABLE_TYPE = EGL_OPENGL_ES2_BIT */
   0x3038
  };
  cfg = NULL;
  ncfg = 0;
  if (!g_mesa_gl.eglChooseConfig(g_mesa_gl.egl_dpy, cfg_attr, &cfg, 1, &ncfg) || ncfg < 1) {
   fprintf(stderr, "[mesa-gl] eglChooseConfig failed ncfg=%d\n", ncfg); fflush(stderr);
   mesa_gl_shutdown();
   return -1;
  }
  g_mesa_gl.egl_ctx = g_mesa_gl.eglCreateContext(g_mesa_gl.egl_dpy, cfg, NULL, ctx_attr);
  g_mesa_gl.gbm_surf = g_mesa_gl.gbm_surface_create(g_mesa_gl.gbm_dev,
                                                    (uint32_t)width, (uint32_t)height,
                                                    MESA_GBM_FORMAT_XRGB8888, MESA_GBM_BO_USE_RENDERING);
  if (!g_mesa_gl.gbm_surf) { fprintf(stderr, "[mesa-gl] gbm_surface_create failed\n"); fflush(stderr); mesa_gl_shutdown(); return -1; }
  g_mesa_gl.egl_surf = g_mesa_gl.eglCreateWindowSurface(g_mesa_gl.egl_dpy, cfg, g_mesa_gl.gbm_surf, NULL);
  if (!g_mesa_gl.egl_ctx || !g_mesa_gl.egl_surf ||
      !g_mesa_gl.eglMakeCurrent(g_mesa_gl.egl_dpy, g_mesa_gl.egl_surf, g_mesa_gl.egl_surf, g_mesa_gl.egl_ctx)) {
   fprintf(stderr, "[mesa-gl] eglMakeCurrent failed ctx=%p surf=%p\n", g_mesa_gl.egl_ctx, g_mesa_gl.egl_surf); fflush(stderr);
   mesa_gl_shutdown();
   return -1;
  }
  g_mesa_gl.gbm_format = MESA_GBM_FORMAT_XRGB8888;
  fprintf(stderr, "[mesa-gl] step=egl_current_ok fmt=XR24\n"); fflush(stderr);
 }

 /* 1. Solid / alpha-blended rectangle shader */
 static const char *vs_src =
  "attribute vec2 aPos;\n"
  "uniform vec4 uRect;\n"
  "void main(){ vec2 p = uRect.xy + aPos * uRect.zw; gl_Position = vec4(p, 0.0, 1.0); }\n";
 static const char *fs_src =
  "precision mediump float;\n"
  "uniform vec4 uColor;\n"
  "void main(){ gl_FragColor = uColor; }\n";
 g_mesa_gl.prog_rect = mesa_gl_build_prog(vs_src, fs_src);
 g_mesa_gl.loc_rect = g_mesa_gl.glGetUniformLocation(g_mesa_gl.prog_rect, "uRect");
 g_mesa_gl.loc_color = g_mesa_gl.glGetUniformLocation(g_mesa_gl.prog_rect, "uColor");

 /* 2. Bilinear textured quad + sub-rect atlas UV + RGBA tint shader */
 if (g_mesa_gl.glGenTextures && g_mesa_gl.glTexImage2D) {
  static const char *tvs_src =
   "attribute vec2 aPos;\n"
   "uniform vec4 uRect;\n"
   "uniform vec4 uUvRect;\n"
   "varying vec2 vUv;\n"
   "void main(){\n"
   "  vUv = uUvRect.xy + vec2(aPos.x, 1.0 - aPos.y) * uUvRect.zw;\n"
   "  vec2 p = uRect.xy + aPos * uRect.zw;\n"
   "  gl_Position = vec4(p, 0.0, 1.0);\n"
   "}\n";
  static const char *tfs_src =
   "precision mediump float;\n"
   "varying vec2 vUv;\n"
   "uniform sampler2D uTex;\n"
   "uniform vec4 uTint;\n"
   "void main(){ gl_FragColor = texture2D(uTex, vUv) * uTint; }\n";
  g_mesa_gl.prog_tex = mesa_gl_build_prog(tvs_src, tfs_src);
  if (g_mesa_gl.prog_tex) {
   g_mesa_gl.loc_tex_rect = g_mesa_gl.glGetUniformLocation(g_mesa_gl.prog_tex, "uRect");
   g_mesa_gl.loc_tex_uv = g_mesa_gl.glGetUniformLocation(g_mesa_gl.prog_tex, "uUvRect");
   g_mesa_gl.loc_tex_tint = g_mesa_gl.glGetUniformLocation(g_mesa_gl.prog_tex, "uTint");
   g_mesa_gl.loc_tex_samp = g_mesa_gl.glGetUniformLocation(g_mesa_gl.prog_tex, "uTex");
   g_mesa_gl.glGenTextures(MESA_UI_TEX_SLOTS, g_mesa_gl.ui_tex);
   for (int i = 0; i < MESA_UI_TEX_SLOTS; i++) {
    g_mesa_gl.glBindTexture(0x0DE1 /* GL_TEXTURE_2D */, g_mesa_gl.ui_tex[i]);
    g_mesa_gl.glTexParameteri(0x0DE1, 0x2801 /* GL_TEXTURE_MIN_FILTER */, 0x2601 /* GL_LINEAR */);
    g_mesa_gl.glTexParameteri(0x0DE1, 0x2800 /* GL_TEXTURE_MAG_FILTER */, 0x2601);
    g_mesa_gl.glTexParameteri(0x0DE1, 0x2802 /* GL_TEXTURE_WRAP_S */, 0x812F /* GL_CLAMP_TO_EDGE */);
    g_mesa_gl.glTexParameteri(0x0DE1, 0x2803 /* GL_TEXTURE_WRAP_T */, 0x812F);
   }
  }
 }

 /* 3. Rounded-rect vertical gradient + glass border shader (quadratic corner SDF, no sqrt) */
 {
  static const char *gvs_src =
   "attribute vec2 aPos;\n"
   "uniform vec4 uRect;\n"
   "varying vec2 vLocal;\n"
   "void main(){\n"
   "  vLocal = vec2(aPos.x, 1.0 - aPos.y);\n"
   "  vec2 p = uRect.xy + aPos * uRect.zw;\n"
   "  gl_Position = vec4(p, 0.0, 1.0);\n"
   "}\n";
  static const char *gfs_src =
   "precision mediump float;\n"
   "varying vec2 vLocal;\n"
   "uniform vec4 uTopCol;\n"
   "uniform vec4 uBotCol;\n"
   "uniform vec4 uBrdCol;\n"
   "uniform vec4 uParams;\n" /* (w, h, radius, border_px) */
   "void main(){\n"
   "  vec2 halfSz = uParams.xy * 0.5;\n"
   "  vec2 p = abs((vLocal - 0.5) * uParams.xy);\n"
   "  float r = uParams.z;\n"
   "  vec2 q = max(p - (halfSz - vec2(r)), vec2(0.0));\n"
   "  float d2 = dot(q, q);\n"
   "  float r2 = r * r;\n"
   "  if (d2 > r2) discard;\n"
   "  vec4 fill = mix(uTopCol, uBotCol, vLocal.y);\n"
   "  float ir = max(r - uParams.w, 0.0);\n"
   "  vec2 qi = max(p - (halfSz - vec2(r)), vec2(0.0));\n"
   "  float edge = max(p.x - (halfSz.x - uParams.w), p.y - (halfSz.y - uParams.w));\n"
   "  float isBrd = (edge > 0.0 || dot(qi, qi) > ir * ir) ? 1.0 : 0.0;\n"
   "  gl_FragColor = mix(fill, uBrdCol, isBrd * uBrdCol.a);\n"
   "}\n";
  g_mesa_gl.prog_grad = mesa_gl_build_prog(gvs_src, gfs_src);
  if (g_mesa_gl.prog_grad) {
   g_mesa_gl.loc_grad_rect = g_mesa_gl.glGetUniformLocation(g_mesa_gl.prog_grad, "uRect");
   g_mesa_gl.loc_grad_top = g_mesa_gl.glGetUniformLocation(g_mesa_gl.prog_grad, "uTopCol");
   g_mesa_gl.loc_grad_bot = g_mesa_gl.glGetUniformLocation(g_mesa_gl.prog_grad, "uBotCol");
   g_mesa_gl.loc_grad_brd = g_mesa_gl.glGetUniformLocation(g_mesa_gl.prog_grad, "uBrdCol");
   g_mesa_gl.loc_grad_params = g_mesa_gl.glGetUniformLocation(g_mesa_gl.prog_grad, "uParams");
  }

  /* 4. Soft drop-shadow rounded-rect fragment shader (quadratic falloff, no sqrt) */
  static const char *sfs_src =
   "precision mediump float;\n"
   "varying vec2 vLocal;\n"
   "uniform vec4 uColor;\n"
   "uniform vec4 uParams;\n" /* (w, h, radius, spread) */
   "void main(){\n"
   "  vec2 halfSz = uParams.xy * 0.5;\n"
   "  vec2 p = abs((vLocal - 0.5) * uParams.xy);\n"
   "  float pad = uParams.z + uParams.w;\n"
   "  vec2 q = max(p - max(halfSz - vec2(pad), vec2(0.0)), vec2(0.0));\n"
   "  float t = clamp(1.0 - dot(q, q) / max(pad * pad, 1.0), 0.0, 1.0);\n"
   "  gl_FragColor = vec4(uColor.rgb, uColor.a * t * t);\n"
   "}\n";
  g_mesa_gl.prog_shadow = mesa_gl_build_prog(gvs_src, sfs_src);
  if (g_mesa_gl.prog_shadow) {
   g_mesa_gl.loc_shad_rect = g_mesa_gl.glGetUniformLocation(g_mesa_gl.prog_shadow, "uRect");
   g_mesa_gl.loc_shad_color = g_mesa_gl.glGetUniformLocation(g_mesa_gl.prog_shadow, "uColor");
   g_mesa_gl.loc_shad_params = g_mesa_gl.glGetUniformLocation(g_mesa_gl.prog_shadow, "uParams");
  }
 }

 const unsigned char *r = g_mesa_gl.glGetString(0x1F01); /* GL_RENDERER */
 snprintf(g_mesa_gl.renderer, sizeof g_mesa_gl.renderer, "%s", r ? (const char *)r : "Mesa");
 g_mesa_gl.width = width;
 g_mesa_gl.height = height;
 g_mesa_gl.ready = 1;
 fprintf(stderr, "[mesa-gl] shaders rect=%u tex=%u grad=%u shadow=%u scanout565=%d\n",
         g_mesa_gl.prog_rect, g_mesa_gl.prog_tex, g_mesa_gl.prog_grad,
         g_mesa_gl.prog_shadow, g_mesa_gl.scanout_rgb565);
 fflush(stderr);
 return 0;
}

static void mesa_gl_begin_frame(uint32_t clear_argb)
{
 if (!g_mesa_gl.ready) return;
 float a = ((clear_argb >> 24) & 0xff) / 255.0f;
 float r = ((clear_argb >> 16) & 0xff) / 255.0f;
 float g = ((clear_argb >> 8) & 0xff) / 255.0f;
 float b = (clear_argb & 0xff) / 255.0f;
 g_mesa_gl.glViewport(0, 0, g_mesa_gl.width, g_mesa_gl.height);
 if (g_mesa_gl.glEnable && g_mesa_gl.glBlendFunc) {
  g_mesa_gl.glEnable(0x0BE2 /* GL_BLEND */);
  g_mesa_gl.glBlendFunc(0x0302 /* GL_SRC_ALPHA */, 0x0303 /* GL_ONE_MINUS_SRC_ALPHA */);
 }
 g_mesa_gl.glClearColor(r, g, b, a);
 g_mesa_gl.glClear(0x4000); /* GL_COLOR_BUFFER_BIT */
}

static void mesa_gl_draw_rect(int x, int y, int w, int h, uint32_t argb)
{
 if (!g_mesa_gl.ready || !g_mesa_gl.prog_rect || w <= 0 || h <= 0) return;
 static const float quad[8] = { 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f };
 float nx = (2.0f * x) / g_mesa_gl.width - 1.0f;
 float ny = 1.0f - (2.0f * (y + h)) / g_mesa_gl.height;
 float nw = (2.0f * w) / g_mesa_gl.width;
 float nh = (2.0f * h) / g_mesa_gl.height;
 float a = ((argb >> 24) & 0xff) / 255.0f;
 float r = ((argb >> 16) & 0xff) / 255.0f;
 float g = ((argb >> 8) & 0xff) / 255.0f;
 float b = (argb & 0xff) / 255.0f;
 g_mesa_gl.glUseProgram(g_mesa_gl.prog_rect);
 g_mesa_gl.glUniform4f(g_mesa_gl.loc_rect, nx, ny, nw, nh);
 g_mesa_gl.glUniform4f(g_mesa_gl.loc_color, r, g, b, a);
 g_mesa_gl.glEnableVertexAttribArray(0);
 g_mesa_gl.glVertexAttribPointer(0, 2, 0x1406 /* GL_FLOAT */, 0, 0, quad);
 g_mesa_gl.glDrawArrays(0x0005 /* GL_TRIANGLE_STRIP */, 0, 4);
}

static __attribute__((unused)) void mesa_gl_draw_rr_grad(
 int x, int y, int w, int h, float radius,
 uint32_t top_argb, uint32_t bot_argb, uint32_t brd_argb)
{
 if (!g_mesa_gl.ready || w <= 0 || h <= 0) return;
 if (!g_mesa_gl.prog_grad) {
  mesa_gl_draw_rect(x, y, w, h, top_argb);
  return;
 }
 static const float quad[8] = { 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f };
 float nx = (2.0f * x) / g_mesa_gl.width - 1.0f;
 float ny = 1.0f - (2.0f * (y + h)) / g_mesa_gl.height;
 float nw = (2.0f * w) / g_mesa_gl.width;
 float nh = (2.0f * h) / g_mesa_gl.height;
 g_mesa_gl.glUseProgram(g_mesa_gl.prog_grad);
 g_mesa_gl.glUniform4f(g_mesa_gl.loc_grad_rect, nx, ny, nw, nh);
 g_mesa_gl.glUniform4f(g_mesa_gl.loc_grad_top,
                       ((top_argb >> 16) & 0xff) / 255.0f, ((top_argb >> 8) & 0xff) / 255.0f,
                       (top_argb & 0xff) / 255.0f, ((top_argb >> 24) & 0xff) / 255.0f);
 g_mesa_gl.glUniform4f(g_mesa_gl.loc_grad_bot,
                       ((bot_argb >> 16) & 0xff) / 255.0f, ((bot_argb >> 8) & 0xff) / 255.0f,
                       (bot_argb & 0xff) / 255.0f, ((bot_argb >> 24) & 0xff) / 255.0f);
 g_mesa_gl.glUniform4f(g_mesa_gl.loc_grad_brd,
                       ((brd_argb >> 16) & 0xff) / 255.0f, ((brd_argb >> 8) & 0xff) / 255.0f,
                       (brd_argb & 0xff) / 255.0f, ((brd_argb >> 24) & 0xff) / 255.0f);
 g_mesa_gl.glUniform4f(g_mesa_gl.loc_grad_params, (float)w, (float)h, radius, 1.5f);
 g_mesa_gl.glEnableVertexAttribArray(0);
 g_mesa_gl.glVertexAttribPointer(0, 2, 0x1406, 0, 0, quad);
 g_mesa_gl.glDrawArrays(0x0005, 0, 4);
}

static __attribute__((unused)) void mesa_gl_draw_shadow(
 int x, int y, int w, int h, float radius, float spread, float alpha)
{
 if (!g_mesa_gl.ready || !g_mesa_gl.prog_shadow || w <= 0 || h <= 0 || alpha <= 0.0f) return;
 static const float quad[8] = { 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f };
 int sx = x - (int)spread, sy = y - (int)spread;
 int sw = w + (int)(spread * 2.0f), sh = h + (int)(spread * 2.0f);
 float nx = (2.0f * sx) / g_mesa_gl.width - 1.0f;
 float ny = 1.0f - (2.0f * (sy + sh)) / g_mesa_gl.height;
 float nw = (2.0f * sw) / g_mesa_gl.width;
 float nh = (2.0f * sh) / g_mesa_gl.height;
 g_mesa_gl.glUseProgram(g_mesa_gl.prog_shadow);
 g_mesa_gl.glUniform4f(g_mesa_gl.loc_shad_rect, nx, ny, nw, nh);
 g_mesa_gl.glUniform4f(g_mesa_gl.loc_shad_color, 0.0f, 0.0f, 0.0f, alpha);
 g_mesa_gl.glUniform4f(g_mesa_gl.loc_shad_params, (float)sw, (float)sh, radius, spread);
 g_mesa_gl.glEnableVertexAttribArray(0);
 g_mesa_gl.glVertexAttribPointer(0, 2, 0x1406, 0, 0, quad);
 g_mesa_gl.glDrawArrays(0x0005, 0, 4);
}

static void mesa_gl_end_frame(void)
{
 if (!g_mesa_gl.ready) return;
 g_mesa_gl.eglSwapBuffers(g_mesa_gl.egl_dpy, g_mesa_gl.egl_surf);
}

/* Swap GBM surface and export the rendered front BO as a PRIME DMA-BUF fd for zero-copy KMS flip.
 * Returns >= 0 fd on success (caller owns fd), or -1 if RGB565 scanout/PRIME is unavailable. */
static __attribute__((unused)) int mesa_gl_swap_export_dmabuf(uint32_t *pitch_out, uint32_t *fmt_out)
{
 if (!g_mesa_gl.ready || !g_mesa_gl.scanout_rgb565 ||
     !g_mesa_gl.gbm_surface_lock_front_buffer || !g_mesa_gl.gbm_bo_get_fd)
  return -1;
 g_mesa_gl.eglSwapBuffers(g_mesa_gl.egl_dpy, g_mesa_gl.egl_surf);
 void *bo = g_mesa_gl.gbm_surface_lock_front_buffer(g_mesa_gl.gbm_surf);
 if (!bo) return -1;
 int fd = g_mesa_gl.gbm_bo_get_fd(bo);
 if (fd < 0) {
  if (g_mesa_gl.gbm_surface_release_buffer)
   g_mesa_gl.gbm_surface_release_buffer(g_mesa_gl.gbm_surf, bo);
  return -1;
 }
 if (pitch_out && g_mesa_gl.gbm_bo_get_stride)
  *pitch_out = g_mesa_gl.gbm_bo_get_stride(bo);
 if (fmt_out && g_mesa_gl.gbm_bo_get_format)
  *fmt_out = g_mesa_gl.gbm_bo_get_format(bo);
 if (g_mesa_gl.gbm_prev_bo && g_mesa_gl.gbm_surface_release_buffer)
  g_mesa_gl.gbm_surface_release_buffer(g_mesa_gl.gbm_surf, g_mesa_gl.gbm_prev_bo);
 g_mesa_gl.gbm_prev_bo = g_mesa_gl.gbm_cur_bo;
 g_mesa_gl.gbm_cur_bo = bo;
 return fd;
}

static __attribute__((unused)) uint32_t mesa_gl_hash_rgb565(const uint16_t *pix, int w, int h)
{
 uint32_t n = (uint32_t)w * (uint32_t)h;
 uint32_t hval = 2166136261U ^ n;
 for (uint32_t i = 0; i < n; i += 64U) {
  hval ^= pix[i];
  hval *= 16777619U;
 }
 if (n) { hval ^= pix[n - 1U]; hval *= 16777619U; }
 return hval;
}

/* Upload full or dirty scanline range [y0, y0+rows) of an RGB565 surface into texture slot 0..1. */
static __attribute__((unused)) void mesa_gl_upload_surface_rows(
 int slot, int w, int h, int y0, int rows, const uint16_t *pix)
{
 if (!g_mesa_gl.ready || !g_mesa_gl.prog_tex || !pix ||
     slot < 0 || slot >= MESA_UI_TEX_SLOTS || w <= 0 || h <= 0)
  return;
 g_mesa_gl.glBindTexture(0x0DE1, g_mesa_gl.ui_tex[slot]);
 if (g_mesa_gl.glPixelStorei) g_mesa_gl.glPixelStorei(0x0CF5 /* GL_UNPACK_ALIGNMENT */, 2);
 if (w != g_mesa_gl.ui_tex_w[slot] || h != g_mesa_gl.ui_tex_h[slot]) {
  g_mesa_gl.glTexImage2D(0x0DE1, 0, 0x1907 /* GL_RGB */, w, h, 0,
                         0x1907 /* GL_RGB */, 0x8363 /* GL_UNSIGNED_SHORT_5_6_5 */, pix);
  g_mesa_gl.ui_tex_w[slot] = w;
  g_mesa_gl.ui_tex_h[slot] = h;
  g_mesa_gl.ui_tex_hash[slot] = mesa_gl_hash_rgb565(pix, w, h);
  return;
 }
 if (rows <= 0) return;
 if (y0 < 0) y0 = 0;
 if (y0 >= h) return;
 if (y0 + rows > h) rows = h - y0;
 if (g_mesa_gl.glTexSubImage2D) {
  g_mesa_gl.glTexSubImage2D(0x0DE1, 0, 0, y0, w, rows,
                            0x1907 /* GL_RGB */, 0x8363 /* GL_UNSIGNED_SHORT_5_6_5 */,
                            pix + (size_t)y0 * (size_t)w);
 } else {
  g_mesa_gl.glTexImage2D(0x0DE1, 0, 0x1907, w, h, 0, 0x1907, 0x8363, pix);
 }
 g_mesa_gl.ui_tex_hash[slot] = mesa_gl_hash_rgb565(pix, w, h);
}

static __attribute__((unused)) void mesa_gl_draw_surface(
 int slot, int x, int y, int w, int h, float alpha)
{
 if (!g_mesa_gl.ready || !g_mesa_gl.prog_tex ||
     slot < 0 || slot >= MESA_UI_TEX_SLOTS || !g_mesa_gl.ui_tex_w[slot] || w <= 0 || h <= 0)
  return;
 static const float quad[8] = { 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f };
 float nx = (2.0f * x) / g_mesa_gl.width - 1.0f;
 float ny = 1.0f - (2.0f * (y + h)) / g_mesa_gl.height;
 float nw = (2.0f * w) / g_mesa_gl.width;
 float nh = (2.0f * h) / g_mesa_gl.height;
 if (g_mesa_gl.glActiveTexture) g_mesa_gl.glActiveTexture(0x84C0);
 g_mesa_gl.glBindTexture(0x0DE1, g_mesa_gl.ui_tex[slot]);
 g_mesa_gl.glUseProgram(g_mesa_gl.prog_tex);
 g_mesa_gl.glUniform4f(g_mesa_gl.loc_tex_rect, nx, ny, nw, nh);
 g_mesa_gl.glUniform4f(g_mesa_gl.loc_tex_uv, 0.0f, 0.0f, 1.0f, 1.0f);
 g_mesa_gl.glUniform4f(g_mesa_gl.loc_tex_tint, 1.0f, 1.0f, 1.0f, alpha);
 if (g_mesa_gl.glUniform1i) g_mesa_gl.glUniform1i(g_mesa_gl.loc_tex_samp, 0);
 g_mesa_gl.glEnableVertexAttribArray(0);
 g_mesa_gl.glVertexAttribPointer(0, 2, 0x1406, 0, 0, quad);
 g_mesa_gl.glDrawArrays(0x0005, 0, 4);
}

static __attribute__((unused)) void mesa_gl_draw_rgb565(int x, int y, int w, int h, const uint16_t *pix)
{
 if (!g_mesa_gl.ready || !g_mesa_gl.prog_tex || !pix || w <= 0 || h <= 0) return;
 uint32_t hash = mesa_gl_hash_rgb565(pix, w, h);
 if (w != g_mesa_gl.ui_tex_w[0] || h != g_mesa_gl.ui_tex_h[0] || hash != g_mesa_gl.ui_tex_hash[0])
  mesa_gl_upload_surface_rows(0, w, h, 0, h, pix);
 mesa_gl_draw_surface(0, x, y, w, h, 1.0f);
}

/* Upload 95 ASCII glyphs (10x17 antialiased alpha) into one 256x128 RGBA GLES2 font atlas. */
static __attribute__((unused)) int mesa_gl_init_font_atlas(const unsigned char (*glyphs)[170])
{
 if (!g_mesa_gl.ready || !g_mesa_gl.prog_tex || !glyphs || !g_mesa_gl.glGenTextures) return 0;
 if (g_mesa_gl.font_atlas_ready) return 1;
 const int aw = 256, ah = 128;
 uint8_t *rgba = calloc((size_t)aw * (size_t)ah * 4U, 1U);
 if (!rgba) return 0;
 for (int g = 0; g < 95; g++) {
  int gx = (g % 16) * 16;
  int gy = (g / 16) * 20;
  for (int row = 0; row < 17; row++) {
   for (int col = 0; col < 10; col++) {
    uint8_t a = glyphs[g][row * 10 + col];
    size_t idx = ((size_t)(gy + row) * (size_t)aw + (size_t)(gx + col)) * 4U;
    rgba[idx + 0] = 255U;
    rgba[idx + 1] = 255U;
    rgba[idx + 2] = 255U;
    rgba[idx + 3] = a;
   }
  }
 }
 g_mesa_gl.glGenTextures(1, &g_mesa_gl.ui_font_tex);
 g_mesa_gl.glBindTexture(0x0DE1, g_mesa_gl.ui_font_tex);
 g_mesa_gl.glTexParameteri(0x0DE1, 0x2801, 0x2601); /* GL_LINEAR */
 g_mesa_gl.glTexParameteri(0x0DE1, 0x2800, 0x2601);
 g_mesa_gl.glTexParameteri(0x0DE1, 0x2802, 0x812F);
 g_mesa_gl.glTexParameteri(0x0DE1, 0x2803, 0x812F);
 if (g_mesa_gl.glPixelStorei) g_mesa_gl.glPixelStorei(0x0CF5, 4);
 g_mesa_gl.glTexImage2D(0x0DE1, 0, 0x1908 /* GL_RGBA */, aw, ah, 0,
                        0x1908 /* GL_RGBA */, 0x1401 /* GL_UNSIGNED_BYTE */, rgba);
 free(rgba);
 g_mesa_gl.font_atlas_ready = 1;
 return 1;
}

static __attribute__((unused)) void mesa_gl_draw_text(int x, int y, const char *s, int scale, uint32_t argb)
{
 if (!g_mesa_gl.ready || !g_mesa_gl.prog_tex || !g_mesa_gl.font_atlas_ready || !s || scale < 1) return;
 static const float quad[8] = { 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f };
 float a = ((argb >> 24) & 0xff) / 255.0f;
 float r = ((argb >> 16) & 0xff) / 255.0f;
 float g = ((argb >> 8) & 0xff) / 255.0f;
 float b = (argb & 0xff) / 255.0f;
 int gw = 10 * scale, gh = 17 * scale;
 if (g_mesa_gl.glActiveTexture) g_mesa_gl.glActiveTexture(0x84C0);
 g_mesa_gl.glBindTexture(0x0DE1, g_mesa_gl.ui_font_tex);
 g_mesa_gl.glUseProgram(g_mesa_gl.prog_tex);
 g_mesa_gl.glUniform4f(g_mesa_gl.loc_tex_tint, r, g, b, a);
 if (g_mesa_gl.glUniform1i) g_mesa_gl.glUniform1i(g_mesa_gl.loc_tex_samp, 0);
 g_mesa_gl.glEnableVertexAttribArray(0);
 g_mesa_gl.glVertexAttribPointer(0, 2, 0x1406, 0, 0, quad);
 for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
  unsigned ch = *p;
  if (ch >= 32U && ch <= 126U && ch != ' ') {
   unsigned idx = ch - 32U;
   float u0 = (float)((idx % 16U) * 16U) / 256.0f;
   float v0 = (float)((idx / 16U) * 20U) / 128.0f;
   float du = 10.0f / 256.0f;
   float dv = 17.0f / 128.0f;
   float nx = (2.0f * x) / g_mesa_gl.width - 1.0f;
   float ny = 1.0f - (2.0f * (y + gh)) / g_mesa_gl.height;
   float nw = (2.0f * gw) / g_mesa_gl.width;
   float nh = (2.0f * gh) / g_mesa_gl.height;
   g_mesa_gl.glUniform4f(g_mesa_gl.loc_tex_rect, nx, ny, nw, nh);
   g_mesa_gl.glUniform4f(g_mesa_gl.loc_tex_uv, u0, v0, du, dv);
   g_mesa_gl.glDrawArrays(0x0005, 0, 4);
  }
  x += gw;
 }
}

#endif
