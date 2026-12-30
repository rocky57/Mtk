/* SPDX-License-Identifier: GPL-2.0-only */
/* Optional Mesa GBM + EGL + GLES2 backend for nano-home (loaded via dlopen).
 * Falls back cleanly to CPU/DPI_DMA when Mesa or /dev/dri/renderD128 is absent. */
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

struct mesa_gl_state {
 int ready;
 int drm_fd;
 int width;
 int height;
 void *lib_gbm;
 void *lib_egl;
 void *lib_gles;
 void *gbm_dev;
 void *gbm_surf;
 mesa_egl_display_t egl_dpy;
 mesa_egl_context_t egl_ctx;
 mesa_egl_surface_t egl_surf;
 mesa_gl_uint_t prog_rect;
 mesa_gl_int_t loc_rect;
 mesa_gl_int_t loc_color;
 mesa_gl_uint_t prog_tex;
 mesa_gl_int_t loc_tex_rect;
 mesa_gl_int_t loc_tex_samp;
 mesa_gl_uint_t ui_tex;
 char renderer[96];

 void *(*gbm_create_device)(int fd);
 void (*gbm_device_destroy)(void *dev);
 void *(*gbm_surface_create)(void *dev, uint32_t w, uint32_t h, uint32_t fmt, uint32_t flags);
 void (*gbm_surface_destroy)(void *surf);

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
 mesa_gl_uint_t (*glCreateProgram)(void);
 void (*glAttachShader)(mesa_gl_uint_t prog, mesa_gl_uint_t shader);
 void (*glLinkProgram)(mesa_gl_uint_t prog);
 void (*glUseProgram)(mesa_gl_uint_t prog);
 mesa_gl_int_t (*glGetUniformLocation)(mesa_gl_uint_t prog, const char *name);
 void (*glUniform4f)(mesa_gl_int_t loc, float x, float y, float z, float w);
 void (*glEnableVertexAttribArray)(mesa_gl_uint_t idx);
 void (*glVertexAttribPointer)(mesa_gl_uint_t idx, int size, unsigned int type, unsigned char norm, int stride, const void *ptr);
 void (*glDrawArrays)(unsigned int mode, int first, int count);
 void (*glGenTextures)(int n, mesa_gl_uint_t *tex);
 void (*glBindTexture)(unsigned int target, mesa_gl_uint_t tex);
 void (*glTexParameteri)(unsigned int target, unsigned int pname, int param);
 void (*glTexImage2D)(unsigned int target, int level, int ifmt, int w, int h, int border, unsigned int fmt, unsigned int type, const void *data);
 void (*glTexSubImage2D)(unsigned int target, int level, int xoff, int yoff, int w, int h, unsigned int fmt, unsigned int type, const void *data);
 int ui_tex_w, ui_tex_h;
 uint32_t ui_tex_hash;
 void (*glActiveTexture)(unsigned int tex);
 void (*glUniform1i)(mesa_gl_int_t loc, int v);
 void (*glReadPixels)(int x, int y, int w, int h, unsigned int fmt, unsigned int type, void *data);
 void (*glEnable)(unsigned int cap);
 void (*glBlendFunc)(unsigned int sfactor, unsigned int dfactor);
};

static struct mesa_gl_state g_mesa_gl = { .drm_fd = -1 };

static void mesa_gl_shutdown(void)
{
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
 g_mesa_gl.glCreateProgram = dlsym(g_mesa_gl.lib_gles, "glCreateProgram");
 g_mesa_gl.glAttachShader = dlsym(g_mesa_gl.lib_gles, "glAttachShader");
 g_mesa_gl.glLinkProgram = dlsym(g_mesa_gl.lib_gles, "glLinkProgram");
 g_mesa_gl.glUseProgram = dlsym(g_mesa_gl.lib_gles, "glUseProgram");
 g_mesa_gl.glGetUniformLocation = dlsym(g_mesa_gl.lib_gles, "glGetUniformLocation");
 g_mesa_gl.glUniform4f = dlsym(g_mesa_gl.lib_gles, "glUniform4f");
 g_mesa_gl.glEnableVertexAttribArray = dlsym(g_mesa_gl.lib_gles, "glEnableVertexAttribArray");
 g_mesa_gl.glVertexAttribPointer = dlsym(g_mesa_gl.lib_gles, "glVertexAttribPointer");
 g_mesa_gl.glDrawArrays = dlsym(g_mesa_gl.lib_gles, "glDrawArrays");
 g_mesa_gl.glGenTextures = dlsym(g_mesa_gl.lib_gles, "glGenTextures");
 g_mesa_gl.glBindTexture = dlsym(g_mesa_gl.lib_gles, "glBindTexture");
 g_mesa_gl.glTexParameteri = dlsym(g_mesa_gl.lib_gles, "glTexParameteri");
 g_mesa_gl.glTexImage2D = dlsym(g_mesa_gl.lib_gles, "glTexImage2D");
 g_mesa_gl.glTexSubImage2D = dlsym(g_mesa_gl.lib_gles, "glTexSubImage2D");
 g_mesa_gl.glActiveTexture = dlsym(g_mesa_gl.lib_gles, "glActiveTexture");
 g_mesa_gl.glUniform1i = dlsym(g_mesa_gl.lib_gles, "glUniform1i");
 g_mesa_gl.glReadPixels = dlsym(g_mesa_gl.lib_gles, "glReadPixels");
 g_mesa_gl.glEnable = dlsym(g_mesa_gl.lib_gles, "glEnable");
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

 const int cfg_attr[] = {
  0x3033, 4, /* EGL_SURFACE_TYPE = EGL_WINDOW_BIT */
  0x3040, 4, /* EGL_RENDERABLE_TYPE = EGL_OPENGL_ES2_BIT */
  0x3038
 };
 mesa_egl_config_t cfg = NULL;
 int ncfg = 0;
 if (!g_mesa_gl.eglChooseConfig(g_mesa_gl.egl_dpy, cfg_attr, &cfg, 1, &ncfg) || ncfg < 1) {
  fprintf(stderr, "[mesa-gl] eglChooseConfig failed ncfg=%d\n", ncfg); fflush(stderr);
  mesa_gl_shutdown();
  return -1;
 }
 fprintf(stderr, "[mesa-gl] step=cfg_ok ncfg=%d\n", ncfg); fflush(stderr);

 const int ctx_attr[] = { 0x3098, 2, 0x3038 }; /* EGL_CONTEXT_CLIENT_VERSION = 2 */
 fprintf(stderr, "[mesa-gl] step=ctx_enter w=%d h=%d\n", width, height); fflush(stderr);
 g_mesa_gl.egl_ctx = g_mesa_gl.eglCreateContext(g_mesa_gl.egl_dpy, cfg, NULL, ctx_attr);
 fprintf(stderr, "[mesa-gl] step=ctx_ok ctx=%p err=0x%x\n", g_mesa_gl.egl_ctx, g_mesa_gl.eglGetError ? g_mesa_gl.eglGetError() : 0); fflush(stderr);

 g_mesa_gl.gbm_surf = g_mesa_gl.gbm_surface_create(g_mesa_gl.gbm_dev,
                                                   (uint32_t)width, (uint32_t)height,
                                                   0x34325258U /* XR24 */, 4U /* GBM_BO_USE_RENDERING */);
 if (!g_mesa_gl.gbm_surf) { fprintf(stderr, "[mesa-gl] gbm_surface_create failed\n"); fflush(stderr); mesa_gl_shutdown(); return -1; }
 fprintf(stderr, "[mesa-gl] step=surf_ok\n"); fflush(stderr);

 g_mesa_gl.egl_surf = g_mesa_gl.eglCreateWindowSurface(g_mesa_gl.egl_dpy, cfg, g_mesa_gl.gbm_surf, NULL);
 fprintf(stderr, "[mesa-gl] step=winsurf_ok surf=%p err=0x%x\n", g_mesa_gl.egl_surf, g_mesa_gl.eglGetError ? g_mesa_gl.eglGetError() : 0); fflush(stderr);
 if (!g_mesa_gl.egl_ctx || !g_mesa_gl.egl_surf ||
     !g_mesa_gl.eglMakeCurrent(g_mesa_gl.egl_dpy, g_mesa_gl.egl_surf, g_mesa_gl.egl_surf, g_mesa_gl.egl_ctx)) {
  fprintf(stderr, "[mesa-gl] eglMakeCurrent failed ctx=%p surf=%p\n", g_mesa_gl.egl_ctx, g_mesa_gl.egl_surf); fflush(stderr);
  mesa_gl_shutdown();
  return -1;
 }
 fprintf(stderr, "[mesa-gl] step=egl_current_ok\n"); fflush(stderr);

 static const char *vs_src =
  "attribute vec2 aPos;\n"
  "uniform vec4 uRect;\n"
  "void main(){ vec2 p = uRect.xy + aPos * uRect.zw; gl_Position = vec4(p, 0.0, 1.0); }\n";
 static const char *fs_src =
  "precision mediump float;\n"
  "uniform vec4 uColor;\n"
  "void main(){ gl_FragColor = uColor; }\n";

 mesa_gl_uint_t vs = g_mesa_gl.glCreateShader(0x8B31); /* GL_VERTEX_SHADER */
 mesa_gl_uint_t fs = g_mesa_gl.glCreateShader(0x8B30); /* GL_FRAGMENT_SHADER */
 g_mesa_gl.glShaderSource(vs, 1, &vs_src, NULL);
 g_mesa_gl.glCompileShader(vs);
 g_mesa_gl.glShaderSource(fs, 1, &fs_src, NULL);
 g_mesa_gl.glCompileShader(fs);
 g_mesa_gl.prog_rect = g_mesa_gl.glCreateProgram();
 g_mesa_gl.glAttachShader(g_mesa_gl.prog_rect, vs);
 g_mesa_gl.glAttachShader(g_mesa_gl.prog_rect, fs);
 g_mesa_gl.glLinkProgram(g_mesa_gl.prog_rect);
 g_mesa_gl.loc_rect = g_mesa_gl.glGetUniformLocation(g_mesa_gl.prog_rect, "uRect");
 g_mesa_gl.loc_color = g_mesa_gl.glGetUniformLocation(g_mesa_gl.prog_rect, "uColor");

 if (g_mesa_gl.glGenTextures && g_mesa_gl.glTexImage2D) {
  static const char *tvs_src =
   "attribute vec2 aPos;\n"
   "uniform vec4 uRect;\n"
   "varying vec2 vUv;\n"
   "void main(){ vUv = vec2(aPos.x, 1.0 - aPos.y); vec2 p = uRect.xy + aPos * uRect.zw; gl_Position = vec4(p, 0.0, 1.0); }\n";
  static const char *tfs_src =
   "precision mediump float;\n"
   "varying vec2 vUv;\n"
   "uniform sampler2D uTex;\n"
   "void main(){ gl_FragColor = texture2D(uTex, vUv); }\n";
  mesa_gl_uint_t tvs = g_mesa_gl.glCreateShader(0x8B31);
  mesa_gl_uint_t tfs = g_mesa_gl.glCreateShader(0x8B30);
  g_mesa_gl.glShaderSource(tvs, 1, &tvs_src, NULL);
  g_mesa_gl.glCompileShader(tvs);
  g_mesa_gl.glShaderSource(tfs, 1, &tfs_src, NULL);
  g_mesa_gl.glCompileShader(tfs);
  g_mesa_gl.prog_tex = g_mesa_gl.glCreateProgram();
  g_mesa_gl.glAttachShader(g_mesa_gl.prog_tex, tvs);
  g_mesa_gl.glAttachShader(g_mesa_gl.prog_tex, tfs);
  g_mesa_gl.glLinkProgram(g_mesa_gl.prog_tex);
  g_mesa_gl.loc_tex_rect = g_mesa_gl.glGetUniformLocation(g_mesa_gl.prog_tex, "uRect");
  g_mesa_gl.loc_tex_samp = g_mesa_gl.glGetUniformLocation(g_mesa_gl.prog_tex, "uTex");
  g_mesa_gl.glGenTextures(1, &g_mesa_gl.ui_tex);
  g_mesa_gl.glBindTexture(0x0DE1 /* GL_TEXTURE_2D */, g_mesa_gl.ui_tex);
  g_mesa_gl.glTexParameteri(0x0DE1, 0x2801 /* GL_TEXTURE_MIN_FILTER */, 0x2601 /* GL_LINEAR */);
  g_mesa_gl.glTexParameteri(0x0DE1, 0x2800 /* GL_TEXTURE_MAG_FILTER */, 0x2601);
  g_mesa_gl.glTexParameteri(0x0DE1, 0x2802 /* GL_TEXTURE_WRAP_S */, 0x812F /* GL_CLAMP_TO_EDGE */);
  g_mesa_gl.glTexParameteri(0x0DE1, 0x2803 /* GL_TEXTURE_WRAP_T */, 0x812F);
 }

 const unsigned char *r = g_mesa_gl.glGetString(0x1F01); /* GL_RENDERER */
 snprintf(g_mesa_gl.renderer, sizeof g_mesa_gl.renderer, "%s", r ? (const char *)r : "Mesa");
 g_mesa_gl.width = width;
 g_mesa_gl.height = height;
 g_mesa_gl.ready = 1;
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
 if (!g_mesa_gl.ready || w <= 0 || h <= 0) return;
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

static void mesa_gl_end_frame(void)
{
 if (!g_mesa_gl.ready) return;
 g_mesa_gl.eglSwapBuffers(g_mesa_gl.egl_dpy, g_mesa_gl.egl_surf);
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

static __attribute__((unused)) void mesa_gl_draw_rgb565(int x, int y, int w, int h, const uint16_t *pix)
{
 if (!g_mesa_gl.ready || !g_mesa_gl.prog_tex || !pix || w <= 0 || h <= 0) return;
 static const float quad[8] = { 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f };
 float nx = (2.0f * x) / g_mesa_gl.width - 1.0f;
 float ny = 1.0f - (2.0f * (y + h)) / g_mesa_gl.height;
 float nw = (2.0f * w) / g_mesa_gl.width;
 float nh = (2.0f * h) / g_mesa_gl.height;
 uint32_t hash = mesa_gl_hash_rgb565(pix, w, h);
 g_mesa_gl.glBindTexture(0x0DE1, g_mesa_gl.ui_tex);
 if (w != g_mesa_gl.ui_tex_w || h != g_mesa_gl.ui_tex_h) {
  g_mesa_gl.glTexImage2D(0x0DE1, 0, 0x1907 /* GL_RGB */, w, h, 0,
                         0x1907 /* GL_RGB */, 0x8363 /* GL_UNSIGNED_SHORT_5_6_5 */, pix);
  g_mesa_gl.ui_tex_w = w;
  g_mesa_gl.ui_tex_h = h;
  g_mesa_gl.ui_tex_hash = hash;
 } else if (hash != g_mesa_gl.ui_tex_hash) {
  if (g_mesa_gl.glTexSubImage2D)
   g_mesa_gl.glTexSubImage2D(0x0DE1, 0, 0, 0, w, h,
                             0x1907 /* GL_RGB */, 0x8363 /* GL_UNSIGNED_SHORT_5_6_5 */, pix);
  else
   g_mesa_gl.glTexImage2D(0x0DE1, 0, 0x1907 /* GL_RGB */, w, h, 0,
                          0x1907 /* GL_RGB */, 0x8363 /* GL_UNSIGNED_SHORT_5_6_5 */, pix);
  g_mesa_gl.ui_tex_hash = hash;
 }
 g_mesa_gl.glUseProgram(g_mesa_gl.prog_tex);
 g_mesa_gl.glUniform4f(g_mesa_gl.loc_tex_rect, nx, ny, nw, nh);
 if (g_mesa_gl.glActiveTexture) g_mesa_gl.glActiveTexture(0x84C0);
 if (g_mesa_gl.glUniform1i) g_mesa_gl.glUniform1i(g_mesa_gl.loc_tex_samp, 0);
 g_mesa_gl.glEnableVertexAttribArray(0);
 g_mesa_gl.glVertexAttribPointer(0, 2, 0x1406, 0, 0, quad);
 g_mesa_gl.glDrawArrays(0x0005, 0, 4);
}

#endif
