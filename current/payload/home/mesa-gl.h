/* SPDX-License-Identifier: GPL-2.0-only */
/* Optional Mesa GBM + EGL + GLES2 backend for nano-home (loaded via dlopen).
 * Supports zero-copy RGB565 GBM/PRIME scanout, bilinear GLES2 textured surfaces,
 * rounded-rect gradient + drop-shadow fragment shaders, and a GPU font atlas.
 * Falls back cleanly to CPU/KMS/DPI_DMA when Mesa or /dev/dri/renderD128 is absent. */
#ifndef PD10_MESA_GL_H
#define PD10_MESA_GL_H

#include <dlfcn.h>
#include <errno.h>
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
#define MESA_GBM_FORMAT_ARGB8888 0x34325241U
#define MESA_GBM_BO_USE_SCANOUT   (1U << 0)
#define MESA_GBM_BO_USE_RENDERING (1U << 2)
#define MESA_UI_TEX_SLOTS 2
#define MESA_IMG_TEX_SLOTS 9

struct mesa_gl_state {
 int ready;
 int drm_fd;
 int width;
 int height;
 int scanout_rgb565;
 int scanout_ok;
 int verify_ok;
 int basic_ok, gradient_texture, fragment_ok;
 struct { mesa_gl_uint_t id; uint32_t top, bottom; } ramps[32];
 unsigned next_ramp;
 uint32_t gbm_format;
 void *lib_ota_dri;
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

 mesa_gl_uint_t prog_bg;
 mesa_gl_int_t loc_bg_rect;
 mesa_gl_int_t loc_bg_base;
 mesa_gl_int_t loc_bg_grad;
 mesa_gl_int_t loc_bg_o0;
 mesa_gl_int_t loc_bg_o0c;
 mesa_gl_int_t loc_bg_o1;
 mesa_gl_int_t loc_bg_o1c;
 mesa_gl_int_t loc_bg_o2;
 mesa_gl_int_t loc_bg_o2c;

 mesa_gl_uint_t prog_tex_batch;
 mesa_gl_int_t loc_tb_tint;
 mesa_gl_int_t loc_tb_samp;
 mesa_gl_uint_t prog_blur;
 mesa_gl_int_t loc_blur_rect;
 mesa_gl_int_t loc_blur_uv;
 mesa_gl_int_t loc_blur_texel;
 mesa_gl_int_t loc_blur_tint;
 mesa_gl_int_t loc_blur_rim;
 mesa_gl_int_t loc_blur_params;
 mesa_gl_int_t loc_blur_samp;

 /* Dual full-screen RGB565 surface textures + multi-slot image pool + 3 font atlases */
 mesa_gl_uint_t ui_tex[MESA_UI_TEX_SLOTS];
 int ui_tex_w[MESA_UI_TEX_SLOTS];
 int ui_tex_h[MESA_UI_TEX_SLOTS];
 uint32_t ui_tex_hash[MESA_UI_TEX_SLOTS];

 mesa_gl_uint_t ui_img_tex[MESA_IMG_TEX_SLOTS];
 int ui_img_w[MESA_IMG_TEX_SLOTS];
 int ui_img_h[MESA_IMG_TEX_SLOTS];
 uint32_t ui_img_gen[MESA_IMG_TEX_SLOTS];

 mesa_gl_uint_t ui_font_tex;
 mesa_gl_uint_t ui_font_med_tex;
 mesa_gl_uint_t ui_font_clk_tex;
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
 int (*eglGetConfigAttrib)(mesa_egl_display_t dpy, mesa_egl_config_t config, int attribute, int *value);
 mesa_egl_context_t (*eglCreateContext)(mesa_egl_display_t dpy, mesa_egl_config_t cfg, mesa_egl_context_t share, const int *attrib);
 mesa_egl_surface_t (*eglCreateWindowSurface)(mesa_egl_display_t dpy, mesa_egl_config_t cfg, void *win, const int *attrib);
 int (*eglMakeCurrent)(mesa_egl_display_t dpy, mesa_egl_surface_t draw, mesa_egl_surface_t read, mesa_egl_context_t ctx);
 int (*eglSwapBuffers)(mesa_egl_display_t dpy, mesa_egl_surface_t surf);
 int (*eglDestroySurface)(mesa_egl_display_t dpy, mesa_egl_surface_t surf);
 int (*eglDestroyContext)(mesa_egl_display_t dpy, mesa_egl_context_t ctx);
 int (*eglTerminate)(mesa_egl_display_t dpy);

 const unsigned char *(*glGetString)(unsigned int name);
 unsigned int (*glGetError)(void);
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
 void (*glDisableVertexAttribArray)(mesa_gl_uint_t idx);
 void (*glBindAttribLocation)(mesa_gl_uint_t prog, mesa_gl_uint_t idx, const char *name);
 void (*glVertexAttribPointer)(mesa_gl_uint_t idx, int size, unsigned int type, unsigned char norm, int stride, const void *ptr);
 void (*glDrawArrays)(unsigned int mode, int first, int count);
 void (*glScissor)(int x, int y, int w, int h);
 void (*glGenTextures)(int n, mesa_gl_uint_t *tex);
 void (*glBindTexture)(unsigned int target, mesa_gl_uint_t tex);
 void (*glTexParameteri)(unsigned int target, unsigned int pname, int param);
 void (*glPixelStorei)(unsigned int pname, int param);
 void (*glTexImage2D)(unsigned int target, int level, int ifmt, int w, int h, int border, unsigned int fmt, unsigned int type, const void *data);
 void (*glTexSubImage2D)(unsigned int target, int level, int xoff, int yoff, int w, int h, unsigned int fmt, unsigned int type, const void *data);
 void (*glActiveTexture)(unsigned int tex);
 void (*glUniform1i)(mesa_gl_int_t loc, int v);
 void (*glReadPixels)(int x, int y, int w, int h, unsigned int fmt, unsigned int type, void *data);
 void (*glFinish)(void);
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
 if (g_mesa_gl.egl_dpy && g_mesa_gl.egl_ctx && g_mesa_gl.eglMakeCurrent)
  g_mesa_gl.eglMakeCurrent(g_mesa_gl.egl_dpy, NULL, NULL, NULL);
 if (g_mesa_gl.egl_dpy && g_mesa_gl.egl_surf && g_mesa_gl.eglDestroySurface)
  g_mesa_gl.eglDestroySurface(g_mesa_gl.egl_dpy, g_mesa_gl.egl_surf);
 if (g_mesa_gl.egl_dpy && g_mesa_gl.egl_ctx && g_mesa_gl.eglDestroyContext)
  g_mesa_gl.eglDestroyContext(g_mesa_gl.egl_dpy, g_mesa_gl.egl_ctx);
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
 if (g_mesa_gl.lib_ota_dri) dlclose(g_mesa_gl.lib_ota_dri);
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

/* Mesa also resolves the Gallium SONAME as a dependency of EGL and dri_gbm.
 * Load the verified OTA object first, then prefer its directory to boot aliases. */
static int mesa_gl_load_ota_dri(void)
{
 static const char *const candidates[] = {
  "/run/pd10/ota/lib/sgx_dri.so", "/var/lib/pd10-ota/active/lib/sgx_dri.so"
 };
 static const char paths[] = "/run/pd10/ota/lib:/var/lib/pd10-ota/active/lib:"
                             "/run/pd10/mesa-dri:/lib/pd10-mesa:/usr/lib/pd10-mesa";
 for (size_t i = 0; i < sizeof(candidates) / sizeof(candidates[0]); i++) {
  const char *path = candidates[i];
  if (access(path, R_OK) != 0) continue;
  g_mesa_gl.lib_ota_dri = dlopen(path, RTLD_NOW | RTLD_LOCAL);
  if (!g_mesa_gl.lib_ota_dri) {
   fprintf(stderr, "[mesa-gl] OTA DRI load failed %s (%s)\n", path, dlerror());
   return -1;
  }
  if (setenv("LIBGL_DRIVERS_PATH", paths, 1) != 0 ||
      setenv("GBM_DRIVERS_PATH", paths, 1) != 0) {
   fprintf(stderr, "[mesa-gl] OTA DRI path failed (%s)\n", strerror(errno));
   return -1;
  }
  fprintf(stderr, "[mesa-gl] OTA DRI loaded %s\n", path);
  break;
 }
 return 0;
}

static int mesa_gl_init(int width, int height)
{
 if (g_mesa_gl.ready) return 0;
 g_mesa_gl.drm_fd = open("/dev/dri/renderD128", O_RDWR | O_CLOEXEC);
 if (g_mesa_gl.drm_fd < 0) {
  fprintf(stderr, "[mesa-gl] open renderD128 failed\n");
  return -1;
 }

 if (mesa_gl_load_ota_dri() != 0) {
  mesa_gl_shutdown();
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
 g_mesa_gl.eglGetConfigAttrib = dlsym(g_mesa_gl.lib_egl, "eglGetConfigAttrib");
 g_mesa_gl.eglCreateContext = dlsym(g_mesa_gl.lib_egl, "eglCreateContext");
 g_mesa_gl.eglCreateWindowSurface = dlsym(g_mesa_gl.lib_egl, "eglCreateWindowSurface");
 g_mesa_gl.eglMakeCurrent = dlsym(g_mesa_gl.lib_egl, "eglMakeCurrent");
 g_mesa_gl.eglSwapBuffers = dlsym(g_mesa_gl.lib_egl, "eglSwapBuffers");
 g_mesa_gl.eglDestroySurface = dlsym(g_mesa_gl.lib_egl, "eglDestroySurface");
 g_mesa_gl.eglDestroyContext = dlsym(g_mesa_gl.lib_egl, "eglDestroyContext");
 g_mesa_gl.eglTerminate = dlsym(g_mesa_gl.lib_egl, "eglTerminate");

 g_mesa_gl.glGetString = dlsym(g_mesa_gl.lib_gles, "glGetString");
 g_mesa_gl.glGetError = dlsym(g_mesa_gl.lib_gles, "glGetError");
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
 g_mesa_gl.glDisableVertexAttribArray = dlsym(g_mesa_gl.lib_gles, "glDisableVertexAttribArray");
 g_mesa_gl.glBindAttribLocation = dlsym(g_mesa_gl.lib_gles, "glBindAttribLocation");
 g_mesa_gl.glVertexAttribPointer = dlsym(g_mesa_gl.lib_gles, "glVertexAttribPointer");
 g_mesa_gl.glDrawArrays = dlsym(g_mesa_gl.lib_gles, "glDrawArrays");
 g_mesa_gl.glScissor = dlsym(g_mesa_gl.lib_gles, "glScissor");
 g_mesa_gl.glGenTextures = dlsym(g_mesa_gl.lib_gles, "glGenTextures");
 g_mesa_gl.glBindTexture = dlsym(g_mesa_gl.lib_gles, "glBindTexture");
 g_mesa_gl.glTexParameteri = dlsym(g_mesa_gl.lib_gles, "glTexParameteri");
 g_mesa_gl.glPixelStorei = dlsym(g_mesa_gl.lib_gles, "glPixelStorei");
 g_mesa_gl.glTexImage2D = dlsym(g_mesa_gl.lib_gles, "glTexImage2D");
 g_mesa_gl.glTexSubImage2D = dlsym(g_mesa_gl.lib_gles, "glTexSubImage2D");
 g_mesa_gl.glActiveTexture = dlsym(g_mesa_gl.lib_gles, "glActiveTexture");
 g_mesa_gl.glUniform1i = dlsym(g_mesa_gl.lib_gles, "glUniform1i");
 g_mesa_gl.glReadPixels = dlsym(g_mesa_gl.lib_gles, "glReadPixels");
 g_mesa_gl.glFinish = dlsym(g_mesa_gl.lib_gles, "glFinish");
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
  0x302e, (int)MESA_GBM_FORMAT_RGB565, /* EGL_NATIVE_VISUAL_ID */
  0x3024, 5, /* EGL_RED_SIZE = 5 */
  0x3023, 6, /* EGL_GREEN_SIZE = 6 */
  0x3022, 5, /* EGL_BLUE_SIZE = 5 */
  0x3021, 0, /* EGL_ALPHA_SIZE = 0 */
  0x3038
 };
 if (!getenv("PD10_MESA_SKIP_RG16") &&
     g_mesa_gl.gbm_surface_lock_front_buffer && g_mesa_gl.gbm_bo_get_fd) {
  void *cfgs_565[32];
  int ncfg_565 = 0;
  void *cfg_565_match = NULL;
  if (g_mesa_gl.eglChooseConfig(g_mesa_gl.egl_dpy, cfg_565, cfgs_565, 32, &ncfg_565) && ncfg_565 >= 1) {
   for (int ci = 0; ci < ncfg_565 && ci < 32; ci++) {
    int vid = 0;
    if (g_mesa_gl.eglGetConfigAttrib &&
        g_mesa_gl.eglGetConfigAttrib(g_mesa_gl.egl_dpy, cfgs_565[ci], 0x302e /* EGL_NATIVE_VISUAL_ID */, &vid) &&
        vid == (int)MESA_GBM_FORMAT_RGB565) {
     cfg_565_match = cfgs_565[ci];
     break;
    }
   }
  }
  if (cfg_565_match) {
   cfg = cfg_565_match;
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
     g_mesa_gl.scanout_ok = 1;
     fprintf(stderr, "[mesa-gl] step=scanout_rgb565_ok %dx%d\n", width, height); fflush(stderr);
    } else {
     fprintf(stderr, "[mesa-gl] rg16_egl_fail c=%p w=%p err=0x%04x (fallback XR24)\n",
             c565, w565, g_mesa_gl.eglGetError ? (unsigned)g_mesa_gl.eglGetError() : 0U);
     fflush(stderr);
     if (w565 && g_mesa_gl.eglDestroySurface)
      g_mesa_gl.eglDestroySurface(g_mesa_gl.egl_dpy, w565);
     if (c565 && g_mesa_gl.eglDestroyContext)
      g_mesa_gl.eglDestroyContext(g_mesa_gl.egl_dpy, c565);
     g_mesa_gl.gbm_surface_destroy(s565);
    }
   } else {
    fprintf(stderr, "[mesa-gl] rg16_gbm_create=NULL (fallback XR24)\n"); fflush(stderr);
   }
  } else {
   fprintf(stderr, "[mesa-gl] rg16_no_visual_match ncfg=%d (fallback XR24)\n", ncfg_565); fflush(stderr);
  }
 }

 /* Fallback to XRGB8888/ARGB8888 scanout/rendering surface (PRIME -> DRM KMS -> MDP HW RGB565 -> DPI). */
 if (!g_mesa_gl.egl_surf) {
  const int cfg_xr24[] = {
   0x3033, 4, /* EGL_SURFACE_TYPE = EGL_WINDOW_BIT */
   0x3040, 4, /* EGL_RENDERABLE_TYPE = EGL_OPENGL_ES2_BIT */
   0x302e, (int)MESA_GBM_FORMAT_XRGB8888, /* EGL_NATIVE_VISUAL_ID */
   0x3024, 8, /* EGL_RED_SIZE = 8 */
   0x3023, 8, /* EGL_GREEN_SIZE = 8 */
   0x3022, 8, /* EGL_BLUE_SIZE = 8 */
   0x3021, 0, /* EGL_ALPHA_SIZE = 0 */
   0x3038
  };
  const int cfg_attr[] = {
   0x3033, 4, /* EGL_SURFACE_TYPE = EGL_WINDOW_BIT */
   0x3040, 4, /* EGL_RENDERABLE_TYPE = EGL_OPENGL_ES2_BIT */
   0x3038
  };
  cfg = NULL;
  ncfg = 0;
  {
   void *cfgs_xr[32];
   if (g_mesa_gl.eglChooseConfig(g_mesa_gl.egl_dpy, cfg_xr24, cfgs_xr, 32, &ncfg) && ncfg >= 1) {
    for (int ci = 0; ci < ncfg && ci < 32; ci++) {
     int vid = 0;
     if (g_mesa_gl.eglGetConfigAttrib &&
         g_mesa_gl.eglGetConfigAttrib(g_mesa_gl.egl_dpy, cfgs_xr[ci], 0x302e, &vid) &&
         vid == (int)MESA_GBM_FORMAT_XRGB8888) {
      cfg = cfgs_xr[ci];
      break;
     }
    }
    if (!cfg) cfg = cfgs_xr[0];
   }
  }
  if (!cfg) {
   ncfg = 0;
   if (!g_mesa_gl.eglChooseConfig(g_mesa_gl.egl_dpy, cfg_attr, &cfg, 1, &ncfg) || ncfg < 1) {
    fprintf(stderr, "[mesa-gl] eglChooseConfig failed ncfg=%d\n", ncfg); fflush(stderr);
    mesa_gl_shutdown();
    return -1;
   }
  }
  g_mesa_gl.egl_ctx = g_mesa_gl.eglCreateContext(g_mesa_gl.egl_dpy, cfg, NULL, ctx_attr);
  g_mesa_gl.gbm_surf = g_mesa_gl.gbm_surface_create(g_mesa_gl.gbm_dev,
                                                    (uint32_t)width, (uint32_t)height,
                                                    MESA_GBM_FORMAT_XRGB8888,
                                                    MESA_GBM_BO_USE_SCANOUT | MESA_GBM_BO_USE_RENDERING);
  if (!g_mesa_gl.gbm_surf)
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
  g_mesa_gl.scanout_ok = (g_mesa_gl.gbm_surface_lock_front_buffer && g_mesa_gl.gbm_bo_get_fd) ? 1 : 0;
  fprintf(stderr, "[mesa-gl] step=egl_current_ok fmt=XR24 scanout_ok=%d\n", g_mesa_gl.scanout_ok); fflush(stderr);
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
   g_mesa_gl.glGenTextures(MESA_IMG_TEX_SLOTS, g_mesa_gl.ui_img_tex);
   for (int i = 0; i < MESA_IMG_TEX_SLOTS; i++) {
    g_mesa_gl.glBindTexture(0x0DE1, g_mesa_gl.ui_img_tex[i]);
    g_mesa_gl.glTexParameteri(0x0DE1, 0x2801, 0x2601);
    g_mesa_gl.glTexParameteri(0x0DE1, 0x2800, 0x2601);
    g_mesa_gl.glTexParameteri(0x0DE1, 0x2802, 0x812F);
    g_mesa_gl.glTexParameteri(0x0DE1, 0x2803, 0x812F);
   }
  }
  /* 2b. Batched textured triangles shader (1 draw call per text string) */
  if (g_mesa_gl.glBindAttribLocation) {
   static const char *tbvs_src =
    "attribute vec2 aPos;\n"
    "attribute vec2 aUv;\n"
    "varying vec2 vUv;\n"
    "void main(){ vUv = aUv; gl_Position = vec4(aPos, 0.0, 1.0); }\n";
   mesa_gl_uint_t vs = g_mesa_gl.glCreateShader(0x8B31);
   mesa_gl_uint_t fs = g_mesa_gl.glCreateShader(0x8B30);
   mesa_gl_int_t ok = 1;
   g_mesa_gl.glShaderSource(vs, 1, &tbvs_src, NULL);
   g_mesa_gl.glCompileShader(vs);
   g_mesa_gl.glShaderSource(fs, 1, &tfs_src, NULL);
   g_mesa_gl.glCompileShader(fs);
   mesa_gl_uint_t prog = g_mesa_gl.glCreateProgram();
   g_mesa_gl.glAttachShader(prog, vs);
   g_mesa_gl.glAttachShader(prog, fs);
   g_mesa_gl.glBindAttribLocation(prog, 0, "aPos");
   g_mesa_gl.glBindAttribLocation(prog, 1, "aUv");
   g_mesa_gl.glLinkProgram(prog);
   if (g_mesa_gl.glDeleteShader) { g_mesa_gl.glDeleteShader(vs); g_mesa_gl.glDeleteShader(fs); }
   if (g_mesa_gl.glGetProgramiv) g_mesa_gl.glGetProgramiv(prog, 0x8B82, &ok);
   if (ok) {
    g_mesa_gl.prog_tex_batch = prog;
    g_mesa_gl.loc_tb_tint = g_mesa_gl.glGetUniformLocation(prog, "uTint");
    g_mesa_gl.loc_tb_samp = g_mesa_gl.glGetUniformLocation(prog, "uTex");
   } else if (g_mesa_gl.glDeleteProgram) {
    g_mesa_gl.glDeleteProgram(prog);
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
   "  float r = min(uParams.z, min(halfSz.x, halfSz.y));\n"
   "  vec2 q = max(p - (halfSz - vec2(r)), vec2(0.0));\n"
   "  float d2 = dot(q, q);\n"
   "  if (r > 0.0 && d2 > r * r) discard;\n"
   "  vec4 fill = mix(uTopCol, uBotCol, vLocal.y);\n"
   "  vec4 outCol = fill;\n"
   "  if (uParams.w > 0.0) {\n"
   "    float bw = uParams.w;\n"
   "    float ir = max(r - bw, 0.0);\n"
   "    float edge = max(p.x - (halfSz.x - bw), p.y - (halfSz.y - bw));\n"
   "    if (edge > 0.0 || d2 > ir * ir) {\n"
   "      float ba = uBrdCol.a;\n"
   "      float fa = fill.a * (1.0 - ba);\n"
   "      float oa = ba + fa;\n"
   "      outCol = vec4((uBrdCol.rgb * ba + fill.rgb * fa) / max(oa, 0.001), oa);\n"
   "    }\n"
   "  }\n"
   "  if (outCol.a < 0.004) outCol = vec4(0.0);\n"
   "  gl_FragColor = outCol;\n"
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

  /* 5. Procedural 3-orb mesh gradient background shader (Aurora/Day/Night/Cinema) */
  static const char *bgvs_src =
   "attribute vec2 aPos;\n"
   "uniform vec4 uRect;\n"
   "varying vec2 vPx;\n"
   "void main(){\n"
   "  vPx = vec2(aPos.x * 1024.0, (1.0 - aPos.y) * 600.0);\n"
   "  vec2 p = uRect.xy + aPos * uRect.zw;\n"
   "  gl_Position = vec4(p, 0.0, 1.0);\n"
   "}\n";
  static const char *bgfs_src =
   "precision mediump float;\n"
   "varying vec2 vPx;\n"
   "uniform vec4 uBase;\n"
   "uniform vec4 uGrad;\n"
   "uniform vec4 uOrb0;\n"
   "uniform vec4 uOrb0Col;\n"
   "uniform vec4 uOrb1;\n"
   "uniform vec4 uOrb1Col;\n"
   "uniform vec4 uOrb2;\n"
   "uniform vec4 uOrb2Col;\n"
   "void main(){\n"
   "  vec2 d0 = vPx - uOrb0.xy; float g0 = max(uOrb0.w - dot(d0, d0) * uOrb0.z, 0.0);\n"
   "  vec2 d1 = vPx - uOrb1.xy; float g1 = max(uOrb1.w - dot(d1, d1) * uOrb1.z, 0.0);\n"
   "  vec2 d2 = vPx - uOrb2.xy; float g2 = max(uOrb2.w - dot(d2, d2) * uOrb2.z, 0.0);\n"
   "  vec3 c = uBase.rgb + vec3(vPx.x * uGrad.x + vPx.y * uGrad.y, vPx.y * uGrad.z, vPx.y * uGrad.w);\n"
   "  c += g0 * uOrb0Col.rgb + g1 * uOrb1Col.rgb + g2 * uOrb2Col.rgb;\n"
   "  gl_FragColor = vec4(clamp(c, 0.0, 1.0), 1.0);\n"
   "}\n";
  g_mesa_gl.prog_bg = mesa_gl_build_prog(bgvs_src, bgfs_src);
  if (g_mesa_gl.prog_bg) {
   g_mesa_gl.loc_bg_rect = g_mesa_gl.glGetUniformLocation(g_mesa_gl.prog_bg, "uRect");
   g_mesa_gl.loc_bg_base = g_mesa_gl.glGetUniformLocation(g_mesa_gl.prog_bg, "uBase");
   g_mesa_gl.loc_bg_grad = g_mesa_gl.glGetUniformLocation(g_mesa_gl.prog_bg, "uGrad");
   g_mesa_gl.loc_bg_o0   = g_mesa_gl.glGetUniformLocation(g_mesa_gl.prog_bg, "uOrb0");
   g_mesa_gl.loc_bg_o0c  = g_mesa_gl.glGetUniformLocation(g_mesa_gl.prog_bg, "uOrb0Col");
   g_mesa_gl.loc_bg_o1   = g_mesa_gl.glGetUniformLocation(g_mesa_gl.prog_bg, "uOrb1");
   g_mesa_gl.loc_bg_o1c  = g_mesa_gl.glGetUniformLocation(g_mesa_gl.prog_bg, "uOrb1Col");
   g_mesa_gl.loc_bg_o2   = g_mesa_gl.glGetUniformLocation(g_mesa_gl.prog_bg, "uOrb2");
   g_mesa_gl.loc_bg_o2c  = g_mesa_gl.glGetUniformLocation(g_mesa_gl.prog_bg, "uOrb2Col");
  }
  /* 6. 9-tap frosted-glass blur rounded-rect shader (Power menu / modal glass) */
  static const char *blvs_src =
   "attribute vec2 aPos;\n"
   "uniform vec4 uRect;\n"
   "uniform vec4 uUvRect;\n"
   "varying vec2 vLocal;\n"
   "varying vec2 vUv;\n"
   "void main(){\n"
   "  vLocal = vec2(aPos.x, 1.0 - aPos.y);\n"
   "  vUv = uUvRect.xy + vLocal * uUvRect.zw;\n"
   "  vec2 p = uRect.xy + aPos * uRect.zw;\n"
   "  gl_Position = vec4(p, 0.0, 1.0);\n"
   "}\n";
  static const char *blfs_src =
   "precision mediump float;\n"
   "varying vec2 vLocal;\n"
   "varying vec2 vUv;\n"
   "uniform sampler2D uTex;\n"
   "uniform vec4 uTexel;\n"   /* (dx, dy, has_tex, 0) */
   "uniform vec4 uTint;\n"
   "uniform vec4 uRim;\n"
   "uniform vec4 uParams;\n"  /* (w, h, radius, border_w) */
   "void main(){\n"
   "  vec2 halfSz = uParams.xy * 0.5;\n"
   "  vec2 p = abs((vLocal - 0.5) * uParams.xy);\n"
   "  float r = min(uParams.z, min(halfSz.x, halfSz.y));\n"
   "  vec2 q = max(p - (halfSz - vec2(r)), vec2(0.0));\n"
   "  float d2 = dot(q, q);\n"
   "  if (r > 0.5 && d2 > r * r) discard;\n"
   "  vec3 base = uTint.rgb;\n"
   "  if (uTexel.z > 0.5) {\n"
   "    vec2 d = uTexel.xy;\n"
   "    vec3 acc = texture2D(uTex, vUv).rgb * 0.24;\n"
   "    acc += texture2D(uTex, vUv + vec2( d.x,  0.0)).rgb * 0.12;\n"
   "    acc += texture2D(uTex, vUv + vec2(-d.x,  0.0)).rgb * 0.12;\n"
   "    acc += texture2D(uTex, vUv + vec2( 0.0,  d.y)).rgb * 0.12;\n"
   "    acc += texture2D(uTex, vUv + vec2( 0.0, -d.y)).rgb * 0.12;\n"
   "    acc += texture2D(uTex, vUv + vec2( d.x,  d.y)).rgb * 0.07;\n"
   "    acc += texture2D(uTex, vUv + vec2(-d.x,  d.y)).rgb * 0.07;\n"
   "    acc += texture2D(uTex, vUv + vec2( d.x, -d.y)).rgb * 0.07;\n"
   "    acc += texture2D(uTex, vUv + vec2(-d.x, -d.y)).rgb * 0.07;\n"
   "    base = mix(acc, uTint.rgb, uTint.a);\n"
   "  }\n"
   "  float gloss = clamp(1.0 - vLocal.y * 1.6, 0.0, 1.0) * 0.08;\n"
   "  vec3 col = clamp(base + vec3(gloss), 0.0, 1.0);\n"
   "  float alpha = (uTexel.z > 0.5) ? 0.96 : uTint.a;\n"
   "  if (uParams.w > 0.1 && uRim.a > 0.004) {\n"
   "    float bw = uParams.w;\n"
   "    float inR = max(r - bw, 0.0);\n"
   "    vec2 qi = max(p - (halfSz - vec2(bw + inR)), vec2(0.0));\n"
   "    if ((inR > 0.5 && dot(qi, qi) > inR * inR) || p.x > halfSz.x - bw || p.y > halfSz.y - bw)\n"
   "      col = mix(col, uRim.rgb, uRim.a);\n"
   "  }\n"
   "  gl_FragColor = vec4(col, alpha);\n"
   "}\n";
  g_mesa_gl.prog_blur = mesa_gl_build_prog(blvs_src, blfs_src);
  if (g_mesa_gl.prog_blur) {
   g_mesa_gl.loc_blur_rect = g_mesa_gl.glGetUniformLocation(g_mesa_gl.prog_blur, "uRect");
   g_mesa_gl.loc_blur_uv = g_mesa_gl.glGetUniformLocation(g_mesa_gl.prog_blur, "uUvRect");
   g_mesa_gl.loc_blur_texel = g_mesa_gl.glGetUniformLocation(g_mesa_gl.prog_blur, "uTexel");
   g_mesa_gl.loc_blur_tint = g_mesa_gl.glGetUniformLocation(g_mesa_gl.prog_blur, "uTint");
   g_mesa_gl.loc_blur_rim = g_mesa_gl.glGetUniformLocation(g_mesa_gl.prog_blur, "uRim");
   g_mesa_gl.loc_blur_params = g_mesa_gl.glGetUniformLocation(g_mesa_gl.prog_blur, "uParams");
   g_mesa_gl.loc_blur_samp = g_mesa_gl.glGetUniformLocation(g_mesa_gl.prog_blur, "uTex");
  }
 }

 const unsigned char *r = g_mesa_gl.glGetString(0x1F01); /* GL_RENDERER */
 snprintf(g_mesa_gl.renderer, sizeof g_mesa_gl.renderer, "%s", r ? (const char *)r : "Mesa");
 g_mesa_gl.width = width;
 g_mesa_gl.height = height;
 g_mesa_gl.ready = 1;
 fprintf(stderr, "[mesa-gl] shaders rect=%u tex=%u batch=%u grad=%u shadow=%u bg=%u blur=%u scanout565=%d\n",
         g_mesa_gl.prog_rect, g_mesa_gl.prog_tex, g_mesa_gl.prog_tex_batch, g_mesa_gl.prog_grad,
         g_mesa_gl.prog_shadow, g_mesa_gl.prog_bg, g_mesa_gl.prog_blur, g_mesa_gl.scanout_rgb565);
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

static void mesa_gl_color_strip(int x, int y, int w, int h, uint32_t argb,
                                const float *vertices, unsigned count)
{
 if (!g_mesa_gl.ready || !g_mesa_gl.prog_rect || w <= 0 || h <= 0) return;
 float nx = (2.0f * x) / g_mesa_gl.width - 1.0f;
 float ny = 1.0f - (2.0f * (y + h)) / g_mesa_gl.height;
 float nw = (2.0f * w) / g_mesa_gl.width;
 float nh = (2.0f * h) / g_mesa_gl.height;
 float a = ((argb >> 24) & 0xff) / 255.0f;
 float r = ((argb >> 16) & 0xff) / 255.0f;
 float g = ((argb >> 8) & 0xff) / 255.0f;
 float b = (argb & 0xff) / 255.0f;
 if (a >= 0.996f && g_mesa_gl.glDisable) g_mesa_gl.glDisable(0x0BE2 /* GL_BLEND */);
 g_mesa_gl.glUseProgram(g_mesa_gl.prog_rect);
 g_mesa_gl.glUniform4f(g_mesa_gl.loc_rect, nx, ny, nw, nh);
 g_mesa_gl.glUniform4f(g_mesa_gl.loc_color, r, g, b, a);
 g_mesa_gl.glEnableVertexAttribArray(0);
 g_mesa_gl.glVertexAttribPointer(0, 2, 0x1406 /* GL_FLOAT */, 0, 0, vertices);
 g_mesa_gl.glDrawArrays(0x0005 /* GL_TRIANGLE_STRIP */, 0, count);
 if (a >= 0.996f && g_mesa_gl.glEnable) g_mesa_gl.glEnable(0x0BE2 /* GL_BLEND */);
}

static void mesa_gl_draw_rect(int x, int y, int w, int h, uint32_t argb)
{
 static const float quad[8] = { 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f };
 mesa_gl_color_strip(x, y, w, h, argb, quad, 4);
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
 g_mesa_gl.glUniform4f(g_mesa_gl.loc_grad_params, (float)w, (float)h, radius, brd_argb ? 1.5f : 0.0f);
 g_mesa_gl.glEnableVertexAttribArray(0);
 g_mesa_gl.glVertexAttribPointer(0, 2, 0x1406, 0, 0, quad);
 g_mesa_gl.glDrawArrays(0x0005, 0, 4);
}

static __attribute__((unused)) void mesa_gl_draw_shadow(
 int x, int y, int w, int h, float radius, float spread, float alpha)
{
 if (g_mesa_gl.gradient_texture || !g_mesa_gl.ready || !g_mesa_gl.prog_shadow || w <= 0 || h <= 0 || alpha <= 0.0f) return;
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

/* The parent requests a new frame only after the previous flip completed.
 * Keep the current BO locked until its replacement has reached DPI. */
static void mesa_gl_retire_previous(void)
{
 if (g_mesa_gl.gbm_prev_bo) {
  g_mesa_gl.gbm_surface_release_buffer(g_mesa_gl.gbm_surf, g_mesa_gl.gbm_prev_bo);
  g_mesa_gl.gbm_prev_bo = NULL;
 }
}

/* Swap GBM surface and export the rendered front BO as a PRIME DMA-BUF fd for zero-copy KMS flip.
 * Returns >= 0 fd on success (caller owns fd), or -1 if RGB565 scanout/PRIME is unavailable. */
static int mesa_gl_ui_submit_error(void)
{
 const char *result = getenv("PD10_UI_FRAME_RESULT");
 return !result || !strcmp(result, "pending") ? ENODATA : atoi(result);
}

static struct {
 uint64_t (*clock_us)(void);
 uint64_t finish, swap, lock, fd;
} mesa_trace;

static __attribute__((unused)) int mesa_gl_swap_export_dmabuf(uint32_t *pitch_out, uint32_t *fmt_out,
                                                               int *submit_error)
{
 static int export_logged = 0;
 if (!g_mesa_gl.ready || !g_mesa_gl.scanout_ok ||
     !g_mesa_gl.gbm_surface_lock_front_buffer || !g_mesa_gl.gbm_bo_get_fd ||
     !g_mesa_gl.gbm_surface_release_buffer || !g_mesa_gl.gbm_bo_get_stride ||
     !g_mesa_gl.gbm_bo_get_format || !g_mesa_gl.glFinish || !g_mesa_gl.eglSwapBuffers)
  return -1;
 /* No explicit render fence in the PD10 PRIME path. */
 uint64_t tick = mesa_trace.clock_us ? mesa_trace.clock_us() : 0;
 g_mesa_gl.glFinish();
 if (mesa_trace.clock_us) mesa_trace.finish = mesa_trace.clock_us() - tick;
 *submit_error = mesa_gl_ui_submit_error();
 if (*submit_error && *submit_error != ENODATA)
  return -1;
 if (g_mesa_gl.glGetError && g_mesa_gl.glGetError()) {
  fprintf(stderr, "[mesa-gl] frame GL error before swap\n");
  return -1;
 }
 tick = mesa_trace.clock_us ? mesa_trace.clock_us() : 0;
 int swapped = g_mesa_gl.eglSwapBuffers(g_mesa_gl.egl_dpy, g_mesa_gl.egl_surf);
 if (mesa_trace.clock_us) mesa_trace.swap = mesa_trace.clock_us() - tick;
 *submit_error = mesa_gl_ui_submit_error();
 if (*submit_error)
  return -1;
 if (!swapped) {
  fprintf(stderr, "[mesa-gl] swap failed EGL=0x%x\n",
          g_mesa_gl.eglGetError ? g_mesa_gl.eglGetError() : 0);
  return -1;
 }
 tick = mesa_trace.clock_us ? mesa_trace.clock_us() : 0;
 void *bo = g_mesa_gl.gbm_surface_lock_front_buffer(g_mesa_gl.gbm_surf);
 if (mesa_trace.clock_us) mesa_trace.lock = mesa_trace.clock_us() - tick;
 if (!bo) {
  if (!export_logged++) {
   fprintf(stderr, "[mesa-gl] export fail: lock_front_buffer=NULL errno=%d\n", errno);
   fflush(stderr);
  }
  return -1;
 }
 uint32_t st = g_mesa_gl.gbm_bo_get_stride(bo);
 uint32_t fm = g_mesa_gl.gbm_bo_get_format(bo);
 tick = mesa_trace.clock_us ? mesa_trace.clock_us() : 0;
 int fd = g_mesa_gl.gbm_bo_get_fd(bo);
 if (mesa_trace.clock_us) mesa_trace.fd = mesa_trace.clock_us() - tick;
 if (fd < 0 || !st || !fm || !export_logged++) {
  fprintf(stderr, "[mesa-gl] export bo=%p fd=%d errno=%d fmt=0x%08x stride=%u\n",
          bo, fd, fd < 0 ? errno : 0, (unsigned)fm, (unsigned)st);
 }
 if (fd < 0 || !st || !fm) {
  if (fd >= 0) close(fd);
  g_mesa_gl.gbm_surface_release_buffer(g_mesa_gl.gbm_surf, bo);
  return -1;
 }
 if (pitch_out) *pitch_out = st;
 if (fmt_out) *fmt_out = fm;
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
 if (!g_mesa_gl.ui_font_tex || (g_mesa_gl.glGetError && g_mesa_gl.glGetError())) return 0;
 g_mesa_gl.font_atlas_ready = 1;
 return 1;
}

static __attribute__((unused)) void mesa_gl_init_extra_fonts(
 const unsigned char (*glyphs_med)[680],
 const unsigned char (*glyphs_clk)[13770])
{
 if (!g_mesa_gl.ready || !g_mesa_gl.prog_tex || !g_mesa_gl.glGenTextures) return;
 if (glyphs_med && !g_mesa_gl.ui_font_med_tex) {
  const int aw = 512, ah = 256;
  uint8_t *rgba = calloc((size_t)aw * (size_t)ah * 4U, 1U);
  if (rgba) {
   for (int g = 0; g < 95; g++) {
    int gx = (g % 16) * 32;
    int gy = (g / 16) * 40;
    for (int row = 0; row < 34; row++) {
     for (int col = 0; col < 20; col++) {
      uint8_t a = glyphs_med[g][row * 20 + col];
      size_t idx = ((size_t)(gy + row) * (size_t)aw + (size_t)(gx + col)) * 4U;
      rgba[idx + 0] = 255U; rgba[idx + 1] = 255U; rgba[idx + 2] = 255U; rgba[idx + 3] = a;
     }
    }
   }
   g_mesa_gl.glGenTextures(1, &g_mesa_gl.ui_font_med_tex);
   g_mesa_gl.glBindTexture(0x0DE1, g_mesa_gl.ui_font_med_tex);
   g_mesa_gl.glTexParameteri(0x0DE1, 0x2801, 0x2601);
   g_mesa_gl.glTexParameteri(0x0DE1, 0x2800, 0x2601);
   g_mesa_gl.glTexParameteri(0x0DE1, 0x2802, 0x812F);
   g_mesa_gl.glTexParameteri(0x0DE1, 0x2803, 0x812F);
   if (g_mesa_gl.glPixelStorei) g_mesa_gl.glPixelStorei(0x0CF5, 4);
   g_mesa_gl.glTexImage2D(0x0DE1, 0, 0x1908, aw, ah, 0, 0x1908, 0x1401, rgba);
   free(rgba);
  }
 }
 if (glyphs_clk && !g_mesa_gl.ui_font_clk_tex) {
  const int aw = 512, ah = 512;
  uint8_t *rgba = calloc((size_t)aw * (size_t)ah * 4U, 1U);
  if (rgba) {
   for (int g = 0; g < 12; g++) {
    int gx = (g % 4) * 128;
    int gy = (g / 4) * 160;
    for (int row = 0; row < 153; row++) {
     for (int col = 0; col < 90; col++) {
      uint8_t a = glyphs_clk[g][row * 90 + col];
      size_t idx = ((size_t)(gy + row) * (size_t)aw + (size_t)(gx + col)) * 4U;
      rgba[idx + 0] = 255U; rgba[idx + 1] = 255U; rgba[idx + 2] = 255U; rgba[idx + 3] = a;
     }
    }
   }
   g_mesa_gl.glGenTextures(1, &g_mesa_gl.ui_font_clk_tex);
   g_mesa_gl.glBindTexture(0x0DE1, g_mesa_gl.ui_font_clk_tex);
   g_mesa_gl.glTexParameteri(0x0DE1, 0x2801, 0x2601);
   g_mesa_gl.glTexParameteri(0x0DE1, 0x2800, 0x2601);
   g_mesa_gl.glTexParameteri(0x0DE1, 0x2802, 0x812F);
   g_mesa_gl.glTexParameteri(0x0DE1, 0x2803, 0x812F);
   if (g_mesa_gl.glPixelStorei) g_mesa_gl.glPixelStorei(0x0CF5, 4);
   g_mesa_gl.glTexImage2D(0x0DE1, 0, 0x1908, aw, ah, 0, 0x1908, 0x1401, rgba);
   free(rgba);
  }
 }
}

static __attribute__((unused)) void mesa_gl_sync_image(int slot, int w, int h, uint32_t gen, const uint16_t *pix)
{
 if (!g_mesa_gl.ready || !g_mesa_gl.prog_tex || !pix ||
     slot < 0 || slot >= MESA_IMG_TEX_SLOTS || w <= 0 || h <= 0 || !gen)
  return;
 if (g_mesa_gl.ui_img_gen[slot] == gen && g_mesa_gl.ui_img_w[slot] == w && g_mesa_gl.ui_img_h[slot] == h)
  return;
 g_mesa_gl.glBindTexture(0x0DE1, g_mesa_gl.ui_img_tex[slot]);
 if (g_mesa_gl.glPixelStorei) g_mesa_gl.glPixelStorei(0x0CF5, 2);
 g_mesa_gl.glTexImage2D(0x0DE1, 0, 0x1907, w, h, 0, 0x1907, 0x8363, pix);
 g_mesa_gl.ui_img_w[slot] = w;
 g_mesa_gl.ui_img_h[slot] = h;
 g_mesa_gl.ui_img_gen[slot] = gen;
}

static void mesa_gl_texture_strip(mesa_gl_uint_t tex, int x, int y, int w, int h, uint32_t tint,
                                  const float *vertices, unsigned count)
{
 float nx = (2.0f * x) / g_mesa_gl.width - 1.0f;
 float ny = 1.0f - (2.0f * (y + h)) / g_mesa_gl.height;
 float nw = (2.0f * w) / g_mesa_gl.width;
 float nh = (2.0f * h) / g_mesa_gl.height;
 float a = ((tint >> 24) & 0xff) / 255.0f;
 float r = ((tint >> 16) & 0xff) / 255.0f;
 float g = ((tint >> 8) & 0xff) / 255.0f;
 float b = (tint & 0xff) / 255.0f;
 if (g_mesa_gl.glActiveTexture) g_mesa_gl.glActiveTexture(0x84C0);
 g_mesa_gl.glBindTexture(0x0DE1, tex);
 g_mesa_gl.glUseProgram(g_mesa_gl.prog_tex);
 g_mesa_gl.glUniform4f(g_mesa_gl.loc_tex_rect, nx, ny, nw, nh);
 g_mesa_gl.glUniform4f(g_mesa_gl.loc_tex_uv, 0.0f, 0.0f, 1.0f, 1.0f);
 g_mesa_gl.glUniform4f(g_mesa_gl.loc_tex_tint, r, g, b, a);
 if (g_mesa_gl.glUniform1i) g_mesa_gl.glUniform1i(g_mesa_gl.loc_tex_samp, 0);
 g_mesa_gl.glEnableVertexAttribArray(0);
 g_mesa_gl.glVertexAttribPointer(0, 2, 0x1406, 0, 0, vertices);
 g_mesa_gl.glDrawArrays(0x0005, 0, count);
}

static void mesa_gl_textured_quad(mesa_gl_uint_t tex, int x, int y, int w, int h, uint32_t tint)
{
 static const float quad[8] = { 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f };
 mesa_gl_texture_strip(tex, x, y, w, h, tint, quad, 4);
}

static __attribute__((unused)) void mesa_gl_draw_image(int slot, int x, int y, int w, int h, uint32_t tint)
{
 if (!g_mesa_gl.ready || !g_mesa_gl.prog_tex ||
     slot < 0 || slot >= MESA_IMG_TEX_SLOTS || !g_mesa_gl.ui_img_w[slot] || w <= 0 || h <= 0)
  return;
 mesa_gl_textured_quad(g_mesa_gl.ui_img_tex[slot], x, y, w, h, tint);
}

/* Keep the existing RGBA ramp. The vertex positions clip it to a rounded
 * outline while keeping the gradient aligned to the original rectangle. */
static mesa_gl_uint_t mesa_gl_ramp_texture(uint32_t top, uint32_t bottom)
{
 unsigned i;
 if (!g_mesa_gl.prog_tex) return 0;
 for (i = 0; i < 32; ++i)
  if (g_mesa_gl.ramps[i].id && g_mesa_gl.ramps[i].top == top &&
      g_mesa_gl.ramps[i].bottom == bottom) break;
 if (i == 32) {
  uint8_t rgba[16][2][4];
  static const unsigned shift[] = {16, 8, 0, 24};
  i = g_mesa_gl.next_ramp++ % 32;
  for (unsigned row = 0; row < 16; ++row)
   for (unsigned k = 0; k < 4; ++k) {
    unsigned a = (top >> shift[k]) & 255U, b = (bottom >> shift[k]) & 255U;
    rgba[row][0][k] = rgba[row][1][k] = (uint8_t)((a*(15-row) + b*row + 7)/15);
   }
  if (!g_mesa_gl.ramps[i].id) g_mesa_gl.glGenTextures(1, &g_mesa_gl.ramps[i].id);
  if (!g_mesa_gl.ramps[i].id) return 0;
  if (g_mesa_gl.glActiveTexture) g_mesa_gl.glActiveTexture(0x84C0);
  g_mesa_gl.glBindTexture(0x0DE1, g_mesa_gl.ramps[i].id);
  g_mesa_gl.glTexParameteri(0x0DE1, 0x2801, 0x2601);
  g_mesa_gl.glTexParameteri(0x0DE1, 0x2800, 0x2601);
  g_mesa_gl.glTexParameteri(0x0DE1, 0x2802, 0x812F);
  g_mesa_gl.glTexParameteri(0x0DE1, 0x2803, 0x812F);
  g_mesa_gl.glTexImage2D(0x0DE1, 0, 0x1908, 2, 16, 0, 0x1908, 0x1401, rgba);
  g_mesa_gl.ramps[i].top = top;
  g_mesa_gl.ramps[i].bottom = bottom;
 }
 return g_mesa_gl.ramps[i].id;
}

#define MESA_RR_VERTICES 16

static void mesa_gl_rr_outline(float vertices[MESA_RR_VERTICES][2], int w, int h,
                               float radius, float inset, unsigned steps)
{
 static const float cosine[] = {1.0f, 0.8660254f, 0.5f, 0.0f};
 static const float sine[] = {0.0f, 0.5f, 0.8660254f, 1.0f};

 for (unsigned corner = 0; corner < 4; ++corner) {
  int right = corner == 1 || corner == 2, upper = corner >= 2;
  float cx = right ? w - inset - radius : inset + radius;
  float cy = upper ? h - inset - radius : inset + radius;
  for (unsigned i = 0; i < steps; ++i) {
   float dx = (corner & 1U) ? sine[i] : cosine[i];
   float dy = (corner & 1U) ? cosine[i] : sine[i];
   vertices[corner * steps + i][0] = (cx + (right ? dx : -dx) * radius) / w;
   vertices[corner * steps + i][1] = (cy + (upper ? dy : -dy) * radius) / h;
  }
 }
}

static void mesa_gl_draw_ramp(int x, int y, int w, int h, float radius,
                              uint32_t top, uint32_t bottom, uint32_t edge, float bw)
{
 if (!g_mesa_gl.ready || w <= 0 || h <= 0) return;
 float limit = 0.5f * (w < h ? w : h);
 radius = radius <= 0.0f ? 0.0f : radius > limit ? limit : radius;
 unsigned steps = radius > 0.0f ? 4 : 1, count = 4 * steps;
 float outer[MESA_RR_VERTICES][2], strip[MESA_RR_VERTICES][2];
 mesa_gl_rr_outline(outer, w, h, radius, 0.0f, steps);

 /* Alternate around the convex outline to emit one triangle strip. */
 memcpy(strip[0], outer[0], sizeof strip[0]);
 for (unsigned i = 1; i < count; ++i) {
  unsigned at = (i & 1U) ? (i + 1U) / 2U : count - i / 2U;
  memcpy(strip[i], outer[at], sizeof strip[i]);
 }
 if ((top | bottom) >> 24) {
  mesa_gl_uint_t tex = top == bottom ? 0 : mesa_gl_ramp_texture(top, bottom);
  if (tex)
   mesa_gl_texture_strip(tex, x, y, w, h, 0xffffffffU, strip[0], count);
  else if (top >> 24)
   mesa_gl_color_strip(x, y, w, h, top, strip[0], count);
 }

 if (!(edge >> 24) || bw <= 0.0f) return;
 if (bw >= limit) {
  mesa_gl_color_strip(x, y, w, h, edge, strip[0], count);
  return;
 }

 float inner_radius = radius > bw ? radius - bw : 0.0f;
 float inner[MESA_RR_VERTICES][2], rim[2 * (MESA_RR_VERTICES + 1)][2];
 mesa_gl_rr_outline(inner, w, h, inner_radius, bw, steps);
 for (unsigned i = 0; i <= count; ++i) {
  unsigned at = i == count ? 0 : i;
  memcpy(rim[2 * i], outer[at], sizeof rim[0]);
  memcpy(rim[2 * i + 1], inner[at], sizeof rim[0]);
 }
 mesa_gl_color_strip(x, y, w, h, edge, rim[0], 2 * (count + 1));
}

static __attribute__((unused)) void mesa_gl_draw_bg_mesh(int mode, int x, int y, int w, int h)
{
 if (!g_mesa_gl.ready || w <= 0 || h <= 0) return;
 if (g_mesa_gl.gradient_texture || !g_mesa_gl.prog_bg) {
  uint32_t fb_col = (mode == 1) ? 0xffe0eef6U : (mode == 2) ? 0xff09090dU : (mode == 3) ? 0xff0a0b10U : 0xff0f172aU;
  mesa_gl_draw_rect(x, y, w, h, fb_col);
  return;
 }
 static const float quad[8] = { 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f };
 float nx = (2.0f * x) / g_mesa_gl.width - 1.0f;
 float ny = 1.0f - (2.0f * (y + h)) / g_mesa_gl.height;
 float nw = (2.0f * w) / g_mesa_gl.width;
 float nh = (2.0f * h) / g_mesa_gl.height;
 g_mesa_gl.glUseProgram(g_mesa_gl.prog_bg);
 g_mesa_gl.glUniform4f(g_mesa_gl.loc_bg_rect, nx, ny, nw, nh);
 if (mode == 1) { /* Day */
  g_mesa_gl.glUniform4f(g_mesa_gl.loc_bg_base, 216.0f/255.0f, 230.0f/255.0f, 246.0f/255.0f, 1.0f);
  g_mesa_gl.glUniform4f(g_mesa_gl.loc_bg_grad, 16.0f/(255.0f*1024.0f), 0.0f, -12.0f/(255.0f*600.0f), -18.0f/(255.0f*600.0f));
  g_mesa_gl.glUniform4f(g_mesa_gl.loc_bg_o0, 820.0f, 120.0f, 1.0f/14000.0f, 40.0f);
  g_mesa_gl.glUniform4f(g_mesa_gl.loc_bg_o0c, 0.5f/255.0f, 0.333f/255.0f, 0.0f, 0.0f);
  g_mesa_gl.glUniform4f(g_mesa_gl.loc_bg_o1, 0.0f, 0.0f, 1.0f, 0.0f);
  g_mesa_gl.glUniform4f(g_mesa_gl.loc_bg_o1c, 0.0f, 0.0f, 0.0f, 0.0f);
  g_mesa_gl.glUniform4f(g_mesa_gl.loc_bg_o2, 0.0f, 0.0f, 1.0f, 0.0f);
  g_mesa_gl.glUniform4f(g_mesa_gl.loc_bg_o2c, 0.0f, 0.0f, 0.0f, 0.0f);
 } else if (mode == 2) { /* Night */
  g_mesa_gl.glUniform4f(g_mesa_gl.loc_bg_base, 6.0f/255.0f, 6.0f/255.0f, 10.0f/255.0f, 1.0f);
  g_mesa_gl.glUniform4f(g_mesa_gl.loc_bg_grad, 0.0f, 0.0f, 0.0f, 0.0f);
  g_mesa_gl.glUniform4f(g_mesa_gl.loc_bg_o0, 512.0f, 280.0f, 1.0f/26000.0f, 26.0f);
  g_mesa_gl.glUniform4f(g_mesa_gl.loc_bg_o0c, 1.0f/255.0f, 0.333f/255.0f, 0.0f, 0.0f);
  g_mesa_gl.glUniform4f(g_mesa_gl.loc_bg_o1, 0.0f, 0.0f, 1.0f, 0.0f);
  g_mesa_gl.glUniform4f(g_mesa_gl.loc_bg_o1c, 0.0f, 0.0f, 0.0f, 0.0f);
  g_mesa_gl.glUniform4f(g_mesa_gl.loc_bg_o2, 0.0f, 0.0f, 1.0f, 0.0f);
  g_mesa_gl.glUniform4f(g_mesa_gl.loc_bg_o2c, 0.0f, 0.0f, 0.0f, 0.0f);
 } else if (mode == 3) { /* Cinema (YouTube / HA) */
  g_mesa_gl.glUniform4f(g_mesa_gl.loc_bg_base, 8.0f/255.0f, 9.0f/255.0f, 13.0f/255.0f, 1.0f);
  g_mesa_gl.glUniform4f(g_mesa_gl.loc_bg_grad, 0.0f, 5.0f/(255.0f*600.0f), 6.0f/(255.0f*600.0f), 10.0f/(255.0f*600.0f));
  g_mesa_gl.glUniform4f(g_mesa_gl.loc_bg_o0, 0.0f, 0.0f, 1.0f, 0.0f);
  g_mesa_gl.glUniform4f(g_mesa_gl.loc_bg_o0c, 0.0f, 0.0f, 0.0f, 0.0f);
  g_mesa_gl.glUniform4f(g_mesa_gl.loc_bg_o1, 0.0f, 0.0f, 1.0f, 0.0f);
  g_mesa_gl.glUniform4f(g_mesa_gl.loc_bg_o1c, 0.0f, 0.0f, 0.0f, 0.0f);
  g_mesa_gl.glUniform4f(g_mesa_gl.loc_bg_o2, 0.0f, 0.0f, 1.0f, 0.0f);
  g_mesa_gl.glUniform4f(g_mesa_gl.loc_bg_o2c, 0.0f, 0.0f, 0.0f, 0.0f);
 } else { /* Aurora Dark (mode 0) */
  g_mesa_gl.glUniform4f(g_mesa_gl.loc_bg_base, 10.0f/255.0f, 17.0f/255.0f, 34.0f/255.0f, 1.0f);
  g_mesa_gl.glUniform4f(g_mesa_gl.loc_bg_grad, 0.0f, 8.0f/(255.0f*600.0f), 0.0f, 0.0f);
  g_mesa_gl.glUniform4f(g_mesa_gl.loc_bg_o0, 210.0f, 110.0f, 1.0f/2900.0f, 92.0f);
  g_mesa_gl.glUniform4f(g_mesa_gl.loc_bg_o0c, 0.0f, 0.75f/255.0f, 1.0f/255.0f, 0.0f);
  g_mesa_gl.glUniform4f(g_mesa_gl.loc_bg_o1, 810.0f, 190.0f, 1.0f/3100.0f, 105.0f);
  g_mesa_gl.glUniform4f(g_mesa_gl.loc_bg_o1c, 0.667f/255.0f, 0.0f, 1.0f/255.0f, 0.0f);
  g_mesa_gl.glUniform4f(g_mesa_gl.loc_bg_o2, 520.0f, 510.0f, 1.0f/3600.0f, 72.0f);
  g_mesa_gl.glUniform4f(g_mesa_gl.loc_bg_o2c, 0.0f, 0.5f/255.0f, 0.667f/255.0f, 0.0f);
 }
 g_mesa_gl.glEnableVertexAttribArray(0);
 g_mesa_gl.glVertexAttribPointer(0, 2, 0x1406, 0, 0, quad);
 g_mesa_gl.glDrawArrays(0x0005, 0, 4);
}

static const char mesa_gl_iso_vertex[] =
  "attribute vec2 aPos; uniform vec4 uRect; varying vec2 vUv;\n"
  "void main(){ vUv = aPos; gl_Position = vec4(uRect.xy + aPos * uRect.zw, 0.0, 1.0); }\n";
static const char mesa_gl_iso_uniform[] =
  "precision mediump float; varying vec2 vUv; uniform vec4 uCol;\n"
  "void main(){ gl_FragColor = uCol + vec4(0.0, vUv.x * 0.01, 0.0, 0.0); }\n";

/* Verify GPU clear + opaque/blended/gradient/textured shaders via readback before taking over scanout.
 * Prevents flipping corrupted/green frames onto the LCD if a format or shader path misbehaves. */
static __attribute__((unused)) int mesa_gl_verify_rendering(void)
{
 if (!g_mesa_gl.ready || !g_mesa_gl.glReadPixels || g_mesa_gl.width < 512 || g_mesa_gl.height < 320)
  return 0;
 uint8_t p_clr[4] = {0}, p_rop[4] = {0}, p_rbl[4] = {0}, p_grad[4] = {0}, p_end[4] = {0}, p_tex[4] = {0};
 uint8_t p_traw[4] = {0}, p_fsc[4] = {0}, p_fsu[4] = {0}, p_fuv[4] = {0};
 static const uint16_t green_2x2[4] = { 0x07e0U, 0x07e0U, 0x07e0U, 0x07e0U };
 static const float quad[8] = { 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f };
 static const char *f_traw =
  "precision mediump float; varying vec2 vUv; uniform sampler2D uTex;\n"
  "void main(){ gl_FragColor = texture2D(uTex, vUv); }\n";
 static const char *f_fsc =
  "precision mediump float; varying vec2 vUv;\n"
  "void main(){ gl_FragColor = vec4(0.1, 0.9, 0.2, 1.0) + vec4(0.0, vUv.x * 0.01, 0.0, 0.0); }\n";
 static const char *f_fuv =
  "precision mediump float; varying vec2 vUv;\n"
  "void main(){ gl_FragColor = vec4(vUv.x, vUv.y, 0.0, 1.0); }\n";
 if (g_mesa_gl.glGetError) while (g_mesa_gl.glGetError() != 0U) {}
 mesa_gl_begin_frame(0xff0a1122U);
 if (g_mesa_gl.glDisable) g_mesa_gl.glDisable(0x0BE2 /* GL_BLEND */);
 mesa_gl_draw_rect(0, 0, 64, 64, 0xffe82020U);
 if (g_mesa_gl.glEnable) g_mesa_gl.glEnable(0x0BE2 /* GL_BLEND */);
 mesa_gl_draw_rect(64, 0, 64, 64, 0x80e82020U);
 if (g_mesa_gl.glDisable) g_mesa_gl.glDisable(0x0BE2 /* GL_BLEND */);
 mesa_gl_draw_rr_grad(128, 0, 64, 64, 8.0f, 0xff0000ffU, 0xffff0000U, 0U);
 mesa_gl_sync_image(0, 2, 2, 1U, green_2x2);
 mesa_gl_draw_image(0, 192, 0, 64, 64, 0xffffffffU);
 {
  mesa_gl_uint_t pr_traw = mesa_gl_build_prog(mesa_gl_iso_vertex, f_traw);
  mesa_gl_uint_t pr_fsc = mesa_gl_build_prog(mesa_gl_iso_vertex, f_fsc);
  mesa_gl_uint_t pr_fsu = mesa_gl_build_prog(mesa_gl_iso_vertex, mesa_gl_iso_uniform);
  mesa_gl_uint_t pr_fuv = mesa_gl_build_prog(mesa_gl_iso_vertex, f_fuv);
  float nw = (2.0f * 64.0f) / g_mesa_gl.width;
  float nh = (2.0f * 64.0f) / g_mesa_gl.height;
  float ny = 1.0f - (2.0f * 64.0f) / g_mesa_gl.height;
  g_mesa_gl.glEnableVertexAttribArray(0);
  g_mesa_gl.glVertexAttribPointer(0, 2, 0x1406, 0, 0, quad);
  if (pr_traw) {
   if (g_mesa_gl.glActiveTexture) g_mesa_gl.glActiveTexture(0x84C0);
   g_mesa_gl.glBindTexture(0x0DE1, g_mesa_gl.ui_img_tex[0]);
   g_mesa_gl.glUseProgram(pr_traw);
   g_mesa_gl.glUniform4f(g_mesa_gl.glGetUniformLocation(pr_traw, "uRect"), (2.0f * 256.0f) / g_mesa_gl.width - 1.0f, ny, nw, nh);
   if (g_mesa_gl.glUniform1i) g_mesa_gl.glUniform1i(g_mesa_gl.glGetUniformLocation(pr_traw, "uTex"), 0);
   g_mesa_gl.glDrawArrays(0x0005, 0, 4);
   if (g_mesa_gl.glDeleteProgram) g_mesa_gl.glDeleteProgram(pr_traw);
  }
  if (pr_fsc) {
   g_mesa_gl.glUseProgram(pr_fsc);
   g_mesa_gl.glUniform4f(g_mesa_gl.glGetUniformLocation(pr_fsc, "uRect"), (2.0f * 320.0f) / g_mesa_gl.width - 1.0f, ny, nw, nh);
   g_mesa_gl.glDrawArrays(0x0005, 0, 4);
   if (g_mesa_gl.glDeleteProgram) g_mesa_gl.glDeleteProgram(pr_fsc);
  }
  if (pr_fsu) {
   g_mesa_gl.glUseProgram(pr_fsu);
   g_mesa_gl.glUniform4f(g_mesa_gl.glGetUniformLocation(pr_fsu, "uRect"), (2.0f * 384.0f) / g_mesa_gl.width - 1.0f, ny, nw, nh);
   g_mesa_gl.glUniform4f(g_mesa_gl.glGetUniformLocation(pr_fsu, "uCol"), 0.1f, 0.4f, 0.9f, 1.0f);
   g_mesa_gl.glDrawArrays(0x0005, 0, 4);
   if (g_mesa_gl.glDeleteProgram) g_mesa_gl.glDeleteProgram(pr_fsu);
  }
  if (pr_fuv) {
   g_mesa_gl.glUseProgram(pr_fuv);
   g_mesa_gl.glUniform4f(g_mesa_gl.glGetUniformLocation(pr_fuv, "uRect"), (2.0f * 448.0f) / g_mesa_gl.width - 1.0f, ny, nw, nh);
   g_mesa_gl.glDrawArrays(0x0005, 0, 4);
   if (g_mesa_gl.glDeleteProgram) g_mesa_gl.glDeleteProgram(pr_fuv);
  }
 }
 g_mesa_gl.ui_img_gen[0] = 0U; g_mesa_gl.ui_img_w[0] = 0; g_mesa_gl.ui_img_h[0] = 0;
 if (g_mesa_gl.glEnable) g_mesa_gl.glEnable(0x0BE2 /* GL_BLEND */);
 if (g_mesa_gl.glFinish) g_mesa_gl.glFinish();
 unsigned int gl_err = g_mesa_gl.glGetError ? g_mesa_gl.glGetError() : 0U;
 g_mesa_gl.glReadPixels(32, g_mesa_gl.height - 1 - 300, 1, 1, 0x1908 /* GL_RGBA */, 0x1401 /* GL_UNSIGNED_BYTE */, p_clr);
 g_mesa_gl.glReadPixels(32, g_mesa_gl.height - 1 - 32, 1, 1, 0x1908, 0x1401, p_rop);
 g_mesa_gl.glReadPixels(96, g_mesa_gl.height - 1 - 32, 1, 1, 0x1908, 0x1401, p_rbl);
 g_mesa_gl.glReadPixels(160, g_mesa_gl.height - 9, 1, 1, 0x1908, 0x1401, p_grad);
 g_mesa_gl.glReadPixels(160, g_mesa_gl.height - 57, 1, 1, 0x1908, 0x1401, p_end);
 g_mesa_gl.glReadPixels(224, g_mesa_gl.height - 1 - 32, 1, 1, 0x1908, 0x1401, p_tex);
 g_mesa_gl.glReadPixels(288, g_mesa_gl.height - 1 - 32, 1, 1, 0x1908, 0x1401, p_traw);
 g_mesa_gl.glReadPixels(352, g_mesa_gl.height - 1 - 32, 1, 1, 0x1908, 0x1401, p_fsc);
 g_mesa_gl.glReadPixels(416, g_mesa_gl.height - 1 - 32, 1, 1, 0x1908, 0x1401, p_fsu);
 g_mesa_gl.glReadPixels(480, g_mesa_gl.height - 1 - 32, 1, 1, 0x1908, 0x1401, p_fuv);
 int clr_ok  = (p_clr[0] < 32 && p_clr[1] >= 8 && p_clr[1] < 40 &&
                p_clr[2] >= 20 && p_clr[2] < 56);
 int rop_ok  = (p_rop[0] > 170 && p_rop[1] < 80 && p_rop[2] < 80);
 int rbl_ok  = (p_rbl[0] > 95 && p_rbl[0] < 155 && p_rbl[1] < 80 && p_rbl[2] < 80);
 int grad_ok = g_mesa_gl.prog_grad && p_grad[2] > 175 && p_grad[0] < 80 && p_grad[1] < 80 &&
               p_end[0] > 175 && p_end[2] < 80 && p_end[1] < 80;
 int tex_ok  = (p_tex[1] > 170 && p_tex[0] < 80 && p_tex[2] < 80);
 if (g_mesa_gl.glGetError) gl_err |= g_mesa_gl.glGetError();
 g_mesa_gl.basic_ok = !gl_err && clr_ok && rop_ok && rbl_ok && tex_ok;
 g_mesa_gl.gradient_texture = 0;
 if (g_mesa_gl.basic_ok && !grad_ok) {
  uint8_t top[4] = {0}, bottom[4] = {0};
  mesa_gl_begin_frame(0xff0a1122U);
  mesa_gl_draw_ramp(128, 0, 64, 64, 0.0f, 0xff0000ffU, 0xffff0000U, 0, 0.0f);
  g_mesa_gl.glReadPixels(160, g_mesa_gl.height-9, 1, 1, 0x1908, 0x1401, top);
  g_mesa_gl.glReadPixels(160, g_mesa_gl.height-57, 1, 1, 0x1908, 0x1401, bottom);
  if (g_mesa_gl.glGetError) gl_err |= g_mesa_gl.glGetError();
  g_mesa_gl.gradient_texture = !gl_err && top[2] > 175 && top[0] < 80 && top[1] < 80 &&
                               bottom[0] > 175 && bottom[2] < 80 && bottom[1] < 80;
 }
 int ok = g_mesa_gl.basic_ok && (grad_ok || g_mesa_gl.gradient_texture);
 g_mesa_gl.fragment_ok = !gl_err &&
  p_fsc[0] < 80 && p_fsc[1] > 180 && p_fsc[2] < 80 &&
  p_fsu[0] < 65 && p_fsu[1] > 65 && p_fsu[1] < 145 && p_fsu[2] > 180;
 fprintf(stderr, "[mesa-gl] basic=%d gradient_shader=%d gradient_texture=%d scanout_capable=%d fragment=%d\n",
         g_mesa_gl.basic_ok, grad_ok, g_mesa_gl.gradient_texture, g_mesa_gl.scanout_ok, g_mesa_gl.fragment_ok);
 fprintf(stderr,
         "[mesa-gl] verify fmt=0x%08x clr=%02x%02x%02x(%d) rop=%02x%02x%02x(%d) rbl=%02x%02x%02x(%d) grad=%02x%02x%02x(%d) tex=%02x%02x%02x(%d) traw=%02x%02x%02x fsc=%02x%02x%02x fsu=%02x%02x%02x fuv=%02x%02x%02x err=0x%x ok=%d\n",
         (unsigned)g_mesa_gl.gbm_format,
         p_clr[0], p_clr[1], p_clr[2], clr_ok,
         p_rop[0], p_rop[1], p_rop[2], rop_ok,
         p_rbl[0], p_rbl[1], p_rbl[2], rbl_ok,
         p_grad[0], p_grad[1], p_grad[2], grad_ok,
         p_tex[0], p_tex[1], p_tex[2], tex_ok,
         p_traw[0], p_traw[1], p_traw[2],
         p_fsc[0], p_fsc[1], p_fsc[2],
         p_fsu[0], p_fsu[1], p_fsu[2],
         p_fuv[0], p_fuv[1], p_fuv[2],
         gl_err, ok);
 fflush(stderr);
 g_mesa_gl.verify_ok = ok;
 return ok;
}

static __attribute__((unused)) int mesa_gl_reinit_xr24(void)
{
 int w = g_mesa_gl.width, h = g_mesa_gl.height;
 if (w <= 0 || h <= 0) return -1;
 mesa_gl_shutdown();
 setenv("PD10_MESA_SKIP_RG16", "1", 1);
 return mesa_gl_init(w, h);
}

/* Exercise one linked program across two submissions, then update both draws
 * before one submission. Use the same shader as the fragment verifier. */
static int mesa_gl_probe_uniform(const char *mode)
{
 if (g_mesa_gl.scanout_rgb565 || !g_mesa_gl.glReadPixels || !g_mesa_gl.glFinish ||
     !g_mesa_gl.glGetError || !g_mesa_gl.glDisable || !g_mesa_gl.glDeleteProgram ||
     getenv("PD10_SA_ALLOC_PROBE") || g_mesa_gl.width < 32 || g_mesa_gl.height < 32)
  return 0;
 static const float quad[8] = {0, 0, 1, 0, 0, 1, 1, 1};
 static const uint8_t colors[][3] = {{47, 86, 221}, {201, 49, 118}, {101, 178, 62}, {152, 75, 43}};
 mesa_gl_uint_t prog = mesa_gl_build_prog(mesa_gl_iso_vertex, mesa_gl_iso_uniform);
 if (!prog) {
  fprintf(stderr, "[mesa-gl] uniform-probe mode=%s failed=shader-link\n", mode);
  return 0;
 }
 mesa_gl_int_t rect = g_mesa_gl.glGetUniformLocation(prog, "uRect");
 mesa_gl_int_t color = g_mesa_gl.glGetUniformLocation(prog, "uCol");
 if (rect < 0 || color < 0) {
  fprintf(stderr, "[mesa-gl] uniform-probe mode=%s failed=uniform-location rect=%d color=%d\n",
          mode, rect, color);
  g_mesa_gl.glDeleteProgram(prog);
  return 0;
 }
 unsigned passed = 0, checked = 0;
 const int needs_primary = !strcmp(mode, "6") || !strcmp(mode, "7");
 for (unsigned pass = 0; pass < 3; pass++) {
  const unsigned draws = pass == 2 ? 2 : 1;
  const uint32_t bg = 0xff0a1122u + pass * 0x010101u;
  char label[32];
  snprintf(label, sizeof label, "%s/%u/sa1", mode, pass + 1);
  if (setenv("PD10_UNIFORM_PROBE", label, 1) != 0)
   break;
  unsetenv("PD10_UNIFORM_RESULT");
  (void)g_mesa_gl.glGetError();
  mesa_gl_begin_frame(bg);
  g_mesa_gl.glDisable(0x0BE2 /* GL_BLEND */);
  g_mesa_gl.glUseProgram(prog);
  g_mesa_gl.glEnableVertexAttribArray(0);
  g_mesa_gl.glVertexAttribPointer(0, 2, 0x1406 /* GL_FLOAT */, 0, 0, quad);
  for (unsigned draw = 0; draw < draws; draw++) {
   const uint8_t *rgb = colors[pass + draw];
   g_mesa_gl.glUniform4f(rect, (float)draw - 1.0f, -1.0f, 1.0f, 1.0f);
   g_mesa_gl.glUniform4f(color, rgb[0] / 255.0f, rgb[1] / 255.0f, rgb[2] / 255.0f, 1.0f);
   g_mesa_gl.glDrawArrays(0x0005 /* GL_TRIANGLE_STRIP */, 0, 4);
  }
  g_mesa_gl.glFinish();
  int rc = -1;
  unsigned irq = 0, status = 0, fault = 0, primary = 0;
  const char *reply = getenv("PD10_UNIFORM_RESULT");
  int submitted = reply && sscanf(reply, "%d %u %x %x %u", &rc, &irq, &status, &fault, &primary) >= 4;
  unsetenv("PD10_UNIFORM_PROBE");
  unsetenv("PD10_UNIFORM_RESULT");
  uint8_t background[4] = {0}, pixels[2][4] = {{0}};
  g_mesa_gl.glReadPixels(g_mesa_gl.width / 4, g_mesa_gl.height * 3 / 4,
                        1, 1, 0x1908, 0x1401, background);
  for (unsigned draw = 0; draw < draws; draw++)
   g_mesa_gl.glReadPixels(g_mesa_gl.width * (1 + 2 * draw) / 4, g_mesa_gl.height / 4,
                         1, 1, 0x1908, 0x1401, pixels[draw]);
  unsigned err = g_mesa_gl.glGetError();
  unsigned bg_rgb = (background[0] << 16) | (background[1] << 8) | background[2];
  int complete = submitted && rc == 0 && irq && !(status & 0x3fffu) && !fault;
  for (unsigned draw = 0; draw < draws; draw++) {
   const uint8_t *rgb = colors[pass + draw];
   const uint8_t *p = pixels[draw];
   unsigned want_g = rgb[1] + 1; /* vUv.x * 0.01 at the centre of the quad */
   int ok = complete && (!needs_primary || primary == 1) && !err && bg_rgb == (bg & 0xffffffu) &&
            abs(p[0] - rgb[0]) <= 1 && abs((int)p[1] - (int)want_g) <= 1 && abs(p[2] - rgb[2]) <= 1;
   checked++;
   passed += ok;
   fprintf(stderr, "[mesa-gl] uniform-probe mode=%s alloc=1 pass=%u draw=%u expected=%02x%02x%02x rgb=%02x%02x%02x bg=%06x want_bg=%06x submitted=%d primary=%u rc=%d irq=%u bif=%08x/%08x err=0x%x result=%s\n",
           mode, pass + 1, draw + 1, rgb[0], want_g, rgb[2], p[0], p[1], p[2],
           bg_rgb, bg & 0xffffffu, submitted, primary, rc, irq, status, fault, err, ok ? "PASS" : "FAIL");
  }
  fflush(stderr);
  if (!complete || err)
   break;
 }
 fprintf(stderr, "[mesa-gl] uniform-summary mode=%s alloc=1 pass=%u checked=%u total=4 confirmed=%d\n",
         mode, passed, checked, passed == 4);
 fflush(stderr);
 if (g_mesa_gl.glEnable) g_mesa_gl.glEnable(0x0BE2 /* GL_BLEND */);
 g_mesa_gl.glUseProgram(0);
 g_mesa_gl.glDeleteProgram(prog);
 return passed == 4;
}

/* Each frame contains only the clear and one opaque quad. The winsys
 * substitutes the probe program only for this marked geometry on XR24. */
enum { MESA_GL_PROBE_SA9 = 1, MESA_GL_PROBE_PRIMARY_PA = 2 };

static int mesa_gl_probe_sa9(void)
{
 static const char *const names[] = {
  "control", "r0-a", "r0-b", "r1-a", "r1-b", "r2-a", "r2-b", "r5-a", "r5-b",
  "limm-a", "limm-b", "doutd-a", "doutd-b", "doutd-b25-a", "doutd-b25-b",
  "pair-1-5-read1", "pair-1-5-read5", "pair-5-1-read1", "pair-5-1-read5",
  "primary-pa-a", "primary-pa-b"
 };
 static const uint32_t colors[] = {0xd03080u, 0xb06090u, 0x40b0e0u};
 static const uint8_t primary_order[] = {0, 1, 2, 3, 4, 5, 7, 8, 6};
 static const char *const temp_pool[] = {"8", "12", "16"};
 enum { primary_trials = sizeof(primary_order), pair_trials = 4, temp_pools = 3,
        secondary_trials = 6, pa_trials = 2,
        matrix_first = 21, matrix_lanes = 4, matrix_samples = 8, iterator_check = 37,
        pa_end = primary_trials + pa_trials, matrix_end = pa_end + 2 * matrix_samples + 1,
        temp_end = matrix_end + pair_trials * temp_pools, trial_end = temp_end + secondary_trials };
 if (g_mesa_gl.scanout_rgb565 || !g_mesa_gl.glReadPixels || !g_mesa_gl.glFinish ||
     !g_mesa_gl.prog_rect || getenv("PD10_SA9_PROBE") || getenv("PD10_SA_ALLOC_PROBE") ||
     getenv("PD10_TEMP_POOL_PROBE") || g_mesa_gl.width < 16 || g_mesa_gl.height < 16)
  return 0;
 unsigned passes = 0, previous_rgb = 0, pair_ok[temp_pools] = {0}, pair_checked[temp_pools] = {0};
 unsigned sa_ok[3] = {0}, sa_checked[3] = {0}, pa_ok = 0, pa_checked = 0;
 unsigned matrix_ok[2] = {0}, matrix_checked[2] = {0};
 unsigned iter_checked = 0, iter_ok = 0;
 int interrupted = 0;
 for (unsigned i = 0; i < trial_end; i++) {
  static const char modes[] = "0123456789abcdefghijklmnopqrstuvwxyzAB";
  unsigned test, pool = 0;
  if (i < primary_trials) {
   test = primary_order[i];
  } else if (i < pa_end) {
   test = 19 + i - primary_trials;
  } else if (i < matrix_end) {
   const unsigned item = i - pa_end;
   test = item == matrix_samples ? iterator_check : matrix_first + item - (item > matrix_samples);
  } else if (i < temp_end) {
   test = 15 + (i - matrix_end) % pair_trials;
   pool = (i - matrix_end) / pair_trials;
  } else {
   test = 9 + i - temp_end;
  }
  char mode[] = {modes[test], 0};
  /* Match the primary USSE probe palette in build-mesa.sh. */
  unsigned expected = test >= 1 && test <= 8 ? 0x203040u + test * 0x0b0d11u :
                      colors[test ? 2 - (test & 1u) : 0];
  unsigned other = 0, pa = 0, iterator = 0, palette = 0;
  uint32_t words[matrix_lanes] = {0};
  int pair = test >= 15 && test < 19;
  if (test >= matrix_first) {
   if (test == iterator_check) {
    iterator = 1;
    expected = 0x112233;
   } else {
    const unsigned row = test - matrix_first;
    iterator = row / matrix_samples;
    palette = (row / matrix_lanes) & 1u;
    pa = 16 + (row % matrix_lanes);
    for (unsigned j = 0; j < matrix_lanes; j++)
     words[j] = palette ? 0x963014u + j * 0x0d1521u : 0x284058u + j * 0x101319u;
    expected = words[pa - 16];
   }
  } else if (pair) {
   unsigned variant = test - 15;
   unsigned r1 = 0xc04010u + variant * 0x030907u;
   unsigned r5 = 0x207080u + variant * 0x041105u;
   expected = variant & 1u ? r5 : r1;
   other = variant & 1u ? r1 : r5;
  }
  uint32_t bg = 0xff0a1122u + test * 0x010101u;
  uint8_t rgba[4] = {0}, background[4] = {0};
  if (setenv("PD10_SA9_PROBE", mode, 1) != 0)
   return 0;
  if (pool > 0 && setenv("PD10_TEMP_POOL_PROBE", temp_pool[pool], 1) != 0) {
   unsetenv("PD10_SA9_PROBE");
   return 0;
  }
  unsetenv("PD10_SA9_RESULT");
  if (g_mesa_gl.glGetError) (void)g_mesa_gl.glGetError();
  mesa_gl_begin_frame(bg);
  mesa_gl_draw_rect(0, 0, 16, 16, 0xff00ff00u);
  g_mesa_gl.glFinish();
  int rc = -1;
  unsigned irq = 0, status = 0, fault = 0;
  const char *reply = getenv("PD10_SA9_RESULT");
  int submitted = reply && sscanf(reply, "%d %u %x %x", &rc, &irq, &status, &fault) == 4;
  g_mesa_gl.glReadPixels(8, g_mesa_gl.height - 1 - 8, 1, 1, 0x1908, 0x1401, rgba);
  g_mesa_gl.glReadPixels(g_mesa_gl.width - 1, 0, 1, 1, 0x1908, 0x1401, background);
  unsigned err = g_mesa_gl.glGetError ? g_mesa_gl.glGetError() : 0;
  unsetenv("PD10_SA9_PROBE");
  unsetenv("PD10_SA9_RESULT");
  unsetenv("PD10_TEMP_POOL_PROBE");
  int complete = submitted && rc == 0 && irq && !(status & 0x3fffu) && !fault;
  unsigned rgb = (rgba[0] << 16) | (rgba[1] << 8) | rgba[2];
  unsigned bg_rgb = (background[0] << 16) | (background[1] << 8) | background[2];
  int ok = complete && !err && rgb == expected && bg_rgb == (bg & 0xffffffu);
  if (test >= matrix_first) {
   int match = -1;
   if (test != iterator_check)
    for (unsigned j = 0; j < matrix_lanes; j++)
     if (rgb == words[j]) match = 16 + (int)j;
   fprintf(stderr, "[mesa-gl] pa-matrix iterator=%u palette=%u pa=%u want=%06x rgb=%06x match_pa=%d bg=%06x want_bg=%06x submitted=%d rc=%d irq=%u bif=%08x/%08x err=0x%x result=%s\n",
           iterator, palette, pa, expected, rgb, match, bg_rgb, bg & 0xffffffu,
           submitted, rc, irq, status, fault, err, ok ? "PASS" : "FAIL");
  } else {
   fprintf(stderr, "[mesa-gl] sa9 case=%s alloc=1 temps=%s expected=%06x rgb=%06x other=%06x other_match=%d bg=%06x want_bg=%06x prev_match=%d submitted=%d rc=%d irq=%u bif=%08x/%08x err=0x%x result=%s\n",
           names[test], pair ? temp_pool[pool] : "default", expected, rgb, other,
           pair && rgb == other,
           bg_rgb, bg & 0xffffffu, ((test >= 1 && test <= 8) || pair) && rgb == previous_rgb, submitted, rc, irq, status, fault, err,
           ok ? "PASS" : "FAIL");
  }
  previous_rgb = rgb;
  fflush(stderr);
  if (test == iterator_check) {
   iter_checked++;
   iter_ok += ok;
  } else if (test >= matrix_first) {
   matrix_checked[iterator]++;
   matrix_ok[iterator] += ok;
  } else if (test >= 19) {
   pa_checked++;
   pa_ok += ok;
  } else if (pair) {
   pair_checked[pool]++;
   pair_ok[pool] += ok;
  } else if (test >= 9) {
   unsigned route = (test - 9) / 2;
   sa_checked[route]++;
   sa_ok[route] += ok;
  }
  if (!complete || err || (!i && !ok)) {
   interrupted = 1;
   break;
  }
  if (test < 15)
   passes += ok;
 }
 for (unsigned p = 0; p < temp_pools; p++)
  fprintf(stderr, "[mesa-gl] temp-summary temps=%s pass=%u checked=%u total=4 confirmed=%d\n",
          temp_pool[p], pair_ok[p], pair_checked[p], pair_ok[p] == 4);
 fprintf(stderr, "[mesa-gl] primary-pa-summary pass=%u checked=%u total=2 confirmed=%d\n",
         pa_ok, pa_checked, pa_ok == 2);
 for (unsigned i = 0; i < 2; i++)
  fprintf(stderr, "[mesa-gl] pa-matrix-summary iterator=%u pass=%u checked=%u total=8\n",
          i, matrix_ok[i], matrix_checked[i]);
 fprintf(stderr, "[mesa-gl] pa-iterator-control pass=%u checked=%u total=1\n", iter_ok, iter_checked);
 fprintf(stderr, "[mesa-gl] sa9-summary alloc=1 limm=%u/%u doutd=%u/%u doutd-b25=%u/%u expected_per_route=2\n",
         sa_ok[0], sa_checked[0], sa_ok[1], sa_checked[1], sa_ok[2], sa_checked[2]);
 fflush(stderr);
 /* The extra trials do not change the original mode-5 pixel gate. */
 return (!interrupted && passes == 15 ? MESA_GL_PROBE_SA9 : 0) |
        (pa_ok == 2 ? MESA_GL_PROBE_PRIMARY_PA : 0);
}

/* Try alternatives before exporting any scanout BO. A new EGL context
 * recompiles the real UI shaders with the candidate's compiler settings. */
static __attribute__((unused)) int mesa_gl_start_verified(int width, int height)
{
 if (mesa_gl_init(width, height) != 0)
  return -1;

 if (!mesa_gl_verify_rendering() && g_mesa_gl.scanout_rgb565) {
  fprintf(stderr, "[mesa-gl] rg16 verify failed -> retrying XR24\n");
  if (mesa_gl_reinit_xr24() != 0)
   return -1;
  mesa_gl_verify_rendering();
 }
 if (getenv("SGX_SA_MODE") || !g_mesa_gl.scanout_ok ||
     (g_mesa_gl.verify_ok && g_mesa_gl.fragment_ok))
  return 0;

 const int probes = mesa_gl_probe_sa9();
 static const struct { const char *mode; int need, verify_uniform; } modes[] = {
  {"7", 0, 1}, {"6", MESA_GL_PROBE_PRIMARY_PA, 1}, {"5", MESA_GL_PROBE_SA9, 0}, {"3", 0, 0}
 };
 for (unsigned i = 0; i < sizeof(modes) / sizeof(modes[0]); i++) {
  const char *mode = modes[i].mode;
  if (modes[i].need && !(probes & modes[i].need))
   continue;
  if (setenv("SGX_SA_MODE", mode, 1) != 0)
   break;
  fprintf(stderr, "[mesa-gl] sa-matrix trying=%s\n", mode);
  fflush(stderr);
  mesa_gl_shutdown();
  if (mesa_gl_init(width, height) == 0) {
   int verified = mesa_gl_verify_rendering() && g_mesa_gl.fragment_ok && g_mesa_gl.scanout_ok;
   if (modes[i].verify_uniform) {
    int uniform_ok = mesa_gl_probe_uniform(mode);
    verified = verified && uniform_ok;
   }
   if (verified) {
    fprintf(stderr, "[mesa-gl] sa-matrix selected=%s\n", mode);
    fflush(stderr);
    return 0;
   }
   if (!modes[i].verify_uniform)
    mesa_gl_probe_uniform(mode);
  }
 }
 unsetenv("SGX_SA_MODE");
 fprintf(stderr, "[mesa-gl] sa-matrix selected=baseline\n");
 fflush(stderr);
 mesa_gl_shutdown();
 if (mesa_gl_init(width, height) != 0)
  return -1;
 mesa_gl_verify_rendering();
 return 0;
}

static __attribute__((unused)) void mesa_gl_draw_line_px(int x0, int y0, int x1, int y1, uint32_t argb)
{
 if (!g_mesa_gl.ready || !g_mesa_gl.prog_rect) return;
 float fx0 = (float)x0 + 0.5f, fy0 = (float)y0 + 0.5f;
 float fx1 = (float)x1 + 0.5f, fy1 = (float)y1 + 0.5f;
 float dx = fx1 - fx0, dy = fy1 - fy0;
 float adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
 float len = (adx > ady ? adx + 0.414f * ady : ady + 0.414f * adx);
 float nx_v = 0.0f, ny_v = 0.75f;
 if (len > 0.5f) { nx_v = (-dy / len) * 0.85f; ny_v = (dx / len) * 0.85f; }
 float v[8];
 float pts[4][2] = {
  { fx0 - nx_v, fy0 - ny_v }, { fx0 + nx_v, fy0 + ny_v },
  { fx1 - nx_v, fy1 - ny_v }, { fx1 + nx_v, fy1 + ny_v }
 };
 for (int i = 0; i < 4; i++) {
  v[i * 2 + 0] = (2.0f * pts[i][0]) / g_mesa_gl.width - 1.0f;
  v[i * 2 + 1] = 1.0f - (2.0f * pts[i][1]) / g_mesa_gl.height;
 }
 float a = ((argb >> 24) & 0xff) / 255.0f;
 float r = ((argb >> 16) & 0xff) / 255.0f;
 float g = ((argb >> 8) & 0xff) / 255.0f;
 float b = (argb & 0xff) / 255.0f;
 g_mesa_gl.glUseProgram(g_mesa_gl.prog_rect);
 g_mesa_gl.glUniform4f(g_mesa_gl.loc_rect, 0.0f, 0.0f, 1.0f, 1.0f);
 g_mesa_gl.glUniform4f(g_mesa_gl.loc_color, r, g, b, a);
 g_mesa_gl.glEnableVertexAttribArray(0);
 g_mesa_gl.glVertexAttribPointer(0, 2, 0x1406, 0, 0, v);
 g_mesa_gl.glDrawArrays(0x0005, 0, 4);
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

#ifdef PD10_GPU_DL_H
static int mesa_gl_apply_scissor(int has_clip, int cx0, int cy0, int cx1, int cy1, int ox)
{
 if (!has_clip || !g_mesa_gl.glScissor || !g_mesa_gl.glEnable || !g_mesa_gl.glDisable) return 1;
 int sx0 = cx0 + ox, sx1 = cx1 + ox;
 int sy0 = cy0, sy1 = cy1;
 if (sx0 < 0) sx0 = 0;
 if (sy0 < 0) sy0 = 0;
 if (sx1 > g_mesa_gl.width) sx1 = g_mesa_gl.width;
 if (sy1 > g_mesa_gl.height) sy1 = g_mesa_gl.height;
 if (sx0 >= sx1 || sy0 >= sy1) return 0;
 g_mesa_gl.glEnable(0x0C11 /* GL_SCISSOR_TEST */);
 g_mesa_gl.glScissor(sx0, g_mesa_gl.height - sy1, sx1 - sx0, sy1 - sy0);
 return 1;
}

static void mesa_gl_clear_scissor(int has_clip)
{
 if (has_clip && g_mesa_gl.glDisable) g_mesa_gl.glDisable(0x0C11);
}

static unsigned mesa_gl_utf8_next(const char **p, const char *end)
{
 const unsigned char *s = (const unsigned char *)*p;
 if (*p >= end) return 0;
 unsigned c = s[0];
 if (c < 0x80U) { (*p)++; return c; }
 size_t n = 0; unsigned val = 0, minv = 0;
 if ((c & 0xe0U) == 0xc0U) { n = 2; val = c & 0x1fU; minv = 0x80U; }
 else if ((c & 0xf0U) == 0xe0U) { n = 3; val = c & 0x0fU; minv = 0x800U; }
 else if ((c & 0xf8U) == 0xf0U) { n = 4; val = c & 0x07U; minv = 0x10000U; }
 else { (*p)++; return '?'; }
 if (*p + n > end) { (*p)++; return '?'; }
 for (size_t i = 1; i < n; i++) {
  if ((s[i] & 0xc0U) != 0x80U) { (*p)++; return '?'; }
  val = (val << 6) | (s[i] & 0x3fU);
 }
 if (val < minv || val > 0x10ffffU || (val >= 0xd800U && val <= 0xdfffU)) { (*p)++; return '?'; }
 *p += n;
 return val;
}

static unsigned char mesa_gl_glyph_base(unsigned cp, int *mark)
{
 *mark = 0;
 switch (cp) {
  case 0x0105: case 0x0104: *mark = 3; return cp == 0x0104 ? 'A' : 'a';
  case 0x0107: case 0x0106: *mark = 1; return cp == 0x0106 ? 'C' : 'c';
  case 0x0119: case 0x0118: *mark = 3; return cp == 0x0118 ? 'E' : 'e';
  case 0x0142: case 0x0141: *mark = 4; return cp == 0x0141 ? 'L' : 'l';
  case 0x0144: case 0x0143: *mark = 1; return cp == 0x0143 ? 'N' : 'n';
  case 0x00f3: case 0x00d3: *mark = 1; return cp == 0x00d3 ? 'O' : 'o';
  case 0x015b: case 0x015a: *mark = 1; return cp == 0x015a ? 'S' : 's';
  case 0x017a: case 0x0179: *mark = 1; return cp == 0x0179 ? 'Z' : 'z';
  case 0x017c: case 0x017b: *mark = 2; return cp == 0x017b ? 'Z' : 'z';
  case 0x00b0: *mark = 5; return ' ';
  case 0x2013: case 0x2014: return '-';
  case 0x2018: case 0x2019: return '\'';
  case 0x201c: case 0x201d: return '"';
  case 0x2022: *mark = 6; return ' ';
  case 0x2026: return '.';
  case 0x2190: *mark = 7; return ' ';
  case 0x2192: *mark = 8; return ' ';
  case 0x25a0: *mark = 9; return ' ';
  case 0x25b6: *mark = 10; return ' ';
  case 0x25cf: *mark = 11; return ' ';
  case 0x2191: *mark = 12; return ' ';
  case 0x2193: *mark = 13; return ' ';
  default: return (cp >= 32U && cp <= 126U) ? (unsigned char)cp : '?';
 }
}

static void mesa_gl_draw_text_dl(int x, int y, const char *s, size_t len, int scale, uint32_t argb)
{
 if (!g_mesa_gl.ready || !g_mesa_gl.prog_tex || !g_mesa_gl.font_atlas_ready || !s || !len || scale < 1)
  return;
 float a = ((argb >> 24) & 0xff) / 255.0f;
 float r = ((argb >> 16) & 0xff) / 255.0f;
 float g = ((argb >> 8) & 0xff) / 255.0f;
 float b = (argb & 0xff) / 255.0f;
 int gw = 10 * scale, gh = 17 * scale;
 int use_clk = (scale >= 3 && g_mesa_gl.ui_font_clk_tex != 0);
 if (use_clk) {
  for (size_t i = 0; i < len; i++) {
   unsigned char b = (unsigned char)s[i];
   if (!((b >= '0' && b <= '9') || b == ':' || b == '-' || b == ' ')) { use_clk = 0; break; }
  }
 }
 int use_med = (!use_clk && scale >= 2 && g_mesa_gl.ui_font_med_tex != 0);
 mesa_gl_uint_t tex = use_clk ? g_mesa_gl.ui_font_clk_tex :
                      use_med ? g_mesa_gl.ui_font_med_tex : g_mesa_gl.ui_font_tex;
 float aw = use_clk ? 512.0f : use_med ? 512.0f : 256.0f;
 float ah = use_clk ? 512.0f : use_med ? 256.0f : 128.0f;

 float pos[128 * 12];
 float uvs[128 * 12];
 int mark_x[64], mark_k[64], nmarks = 0;
 int nq = 0;
 const char *p = s, *end = s + len;
 int cx = x;
 while (p < end) {
  unsigned cp = mesa_gl_utf8_next(&p, end);
  int mark = 0;
  unsigned char ch = mesa_gl_glyph_base(cp, &mark);
  if (mark && nmarks < 64) { mark_x[nmarks] = cx; mark_k[nmarks] = mark; nmarks++; }
  if (ch >= 32U && ch <= 126U && ch != ' ') {
   float u0 = 0.0f, v0 = 0.0f, u1 = 0.0f, v1 = 0.0f;
   int valid = 1;
   if (use_clk) {
    const char *digs = "0123456789:-";
    const char *dp = strchr(digs, (int)ch);
    if (dp) {
     unsigned idx = (unsigned)(dp - digs);
     u0 = (float)((idx % 4U) * 128U) / aw;
     v0 = (float)((idx / 4U) * 160U) / ah;
     u1 = u0 + 90.0f / aw;
     v1 = v0 + 153.0f / ah;
    } else {
     valid = 0;
    }
   } else if (use_med) {
    unsigned idx = (unsigned)(ch - 32U);
    u0 = (float)((idx % 16U) * 32U) / aw;
    v0 = (float)((idx / 16U) * 40U) / ah;
    u1 = u0 + 20.0f / aw;
    v1 = v0 + 34.0f / ah;
   } else {
    unsigned idx = (unsigned)(ch - 32U);
    u0 = (float)((idx % 16U) * 16U) / aw;
    v0 = (float)((idx / 16U) * 20U) / ah;
    u1 = u0 + 10.0f / aw;
    v1 = v0 + 17.0f / ah;
   }
   if (valid && nq < 128) {
    float x0 = (2.0f * cx) / g_mesa_gl.width - 1.0f;
    float x1 = (2.0f * (cx + gw)) / g_mesa_gl.width - 1.0f;
    float y_top = 1.0f - (2.0f * y) / g_mesa_gl.height;
    float y_bot = 1.0f - (2.0f * (y + gh)) / g_mesa_gl.height;
    float *vp = pos + nq * 12;
    float *vt = uvs + nq * 12;
    vp[0] = x0; vp[1] = y_top; vt[0] = u0; vt[1] = v0;
    vp[2] = x1; vp[3] = y_top; vt[2] = u1; vt[3] = v0;
    vp[4] = x0; vp[5] = y_bot; vt[4] = u0; vt[5] = v1;
    vp[6] = x1; vp[7] = y_top; vt[6] = u1; vt[7] = v0;
    vp[8] = x1; vp[9] = y_bot; vt[8] = u1; vt[9] = v1;
    vp[10] = x0; vp[11] = y_bot; vt[10] = u0; vt[11] = v1;
    nq++;
   }
  }
  cx += gw;
 }
 if (nq > 0) {
  if (g_mesa_gl.glActiveTexture) g_mesa_gl.glActiveTexture(0x84C0);
  g_mesa_gl.glBindTexture(0x0DE1, tex);
  if (g_mesa_gl.prog_tex_batch) {
   g_mesa_gl.glUseProgram(g_mesa_gl.prog_tex_batch);
   g_mesa_gl.glUniform4f(g_mesa_gl.loc_tb_tint, r, g, b, a);
   if (g_mesa_gl.glUniform1i) g_mesa_gl.glUniform1i(g_mesa_gl.loc_tb_samp, 0);
   g_mesa_gl.glEnableVertexAttribArray(0);
   g_mesa_gl.glEnableVertexAttribArray(1);
   g_mesa_gl.glVertexAttribPointer(0, 2, 0x1406, 0, 0, pos);
   g_mesa_gl.glVertexAttribPointer(1, 2, 0x1406, 0, 0, uvs);
   g_mesa_gl.glDrawArrays(0x0004 /* GL_TRIANGLES */, 0, nq * 6);
   if (g_mesa_gl.glDisableVertexAttribArray) g_mesa_gl.glDisableVertexAttribArray(1);
  } else {
   static const float quad[8] = { 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f };
   g_mesa_gl.glUseProgram(g_mesa_gl.prog_tex);
   g_mesa_gl.glUniform4f(g_mesa_gl.loc_tex_tint, r, g, b, a);
   if (g_mesa_gl.glUniform1i) g_mesa_gl.glUniform1i(g_mesa_gl.loc_tex_samp, 0);
   g_mesa_gl.glEnableVertexAttribArray(0);
   g_mesa_gl.glVertexAttribPointer(0, 2, 0x1406, 0, 0, quad);
   for (int i = 0; i < nq; i++) {
    float *vp = pos + i * 12;
    float *vt = uvs + i * 12;
    g_mesa_gl.glUniform4f(g_mesa_gl.loc_tex_rect, vp[0], vp[5], vp[2] - vp[0], vp[1] - vp[5]);
    g_mesa_gl.glUniform4f(g_mesa_gl.loc_tex_uv, vt[0], vt[1], vt[2] - vt[0], vt[5] - vt[1]);
    g_mesa_gl.glDrawArrays(0x0005, 0, 4);
   }
  }
 }
 for (int i = 0; i < nmarks; i++) {
  int mx = mark_x[i], mk = mark_k[i];
  if (mk == 1) {
   mesa_gl_draw_rect(mx + 5 * scale, y + 2 * scale, scale, scale, argb);
   mesa_gl_draw_rect(mx + 6 * scale, y + scale, scale, scale, argb);
   mesa_gl_draw_rect(mx + 7 * scale, y, scale, scale, argb);
  } else if (mk == 2) {
   mesa_gl_draw_rect(mx + 4 * scale, y, scale, scale, argb);
  } else if (mk == 3) {
   mesa_gl_draw_rect(mx + 7 * scale, y + 15 * scale, scale, scale, argb);
   mesa_gl_draw_rect(mx + 8 * scale, y + 16 * scale, scale, scale, argb);
  } else if (mk == 4) {
   mesa_gl_draw_rect(mx + 2 * scale, y + 8 * scale, 7 * scale, scale, argb);
  } else if (mk == 5) {
   mesa_gl_draw_rect(mx + 4 * scale, y, 3 * scale, scale, argb);
   mesa_gl_draw_rect(mx + 4 * scale, y + 2 * scale, 3 * scale, scale, argb);
   mesa_gl_draw_rect(mx + 4 * scale, y, scale, 3 * scale, argb);
   mesa_gl_draw_rect(mx + 6 * scale, y, scale, 3 * scale, argb);
  } else if (mk == 6) {
   mesa_gl_draw_rect(mx + 4 * scale, y + 7 * scale, 3 * scale, 3 * scale, argb);
  } else if (mk == 7) { /* ← */
   mesa_gl_draw_rect(mx + 1 * scale, y + 8 * scale, 8 * scale, 2 * scale, argb);
   for (int k = 0; k < 4; k++) {
    mesa_gl_draw_rect(mx + (1 + k) * scale, y + (8 - k) * scale, scale, 2 * scale, argb);
    mesa_gl_draw_rect(mx + (1 + k) * scale, y + (8 + k) * scale, scale, 2 * scale, argb);
   }
  } else if (mk == 8) { /* → */
   mesa_gl_draw_rect(mx + 1 * scale, y + 8 * scale, 8 * scale, 2 * scale, argb);
   for (int k = 0; k < 4; k++) {
    mesa_gl_draw_rect(mx + (8 - k) * scale, y + (8 - k) * scale, scale, 2 * scale, argb);
    mesa_gl_draw_rect(mx + (8 - k) * scale, y + (8 + k) * scale, scale, 2 * scale, argb);
   }
  } else if (mk == 9) { /* ■ */
   mesa_gl_draw_rect(mx + 2 * scale, y + 5 * scale, 7 * scale, 7 * scale, argb);
  } else if (mk == 10) { /* ▶ */
   for (int k = 0; k < 5; k++)
    mesa_gl_draw_rect(mx + (2 + k) * scale, y + (4 + k) * scale, scale, (9 - 2 * k) * scale, argb);
  } else if (mk == 11) { /* ● */
   mesa_gl_draw_rect(mx + 3 * scale, y + 6 * scale, 5 * scale, 6 * scale, argb);
   mesa_gl_draw_rect(mx + 2 * scale, y + 7 * scale, 7 * scale, 4 * scale, argb);
  } else if (mk == 12) { /* ↑ */
   mesa_gl_draw_rect(mx + 4 * scale, y + 4 * scale, 2 * scale, 9 * scale, argb);
   for (int k = 0; k < 4; k++) {
    mesa_gl_draw_rect(mx + (4 - k) * scale, y + (4 + k) * scale, 2 * scale, scale, argb);
    mesa_gl_draw_rect(mx + (4 + k) * scale, y + (4 + k) * scale, 2 * scale, scale, argb);
   }
  } else if (mk == 13) { /* ↓ */
   mesa_gl_draw_rect(mx + 4 * scale, y + 4 * scale, 2 * scale, 9 * scale, argb);
   for (int k = 0; k < 4; k++) {
    mesa_gl_draw_rect(mx + (4 - k) * scale, y + (12 - k) * scale, 2 * scale, scale, argb);
    mesa_gl_draw_rect(mx + (4 + k) * scale, y + (12 - k) * scale, 2 * scale, scale, argb);
   }
  }
 }
}

static __attribute__((unused)) void mesa_gl_exec_dl(const struct gpu_dl *dl, int ox)
{
 if (!g_mesa_gl.ready || !dl) return;
 uint32_t n = dl->count <= GPU_DL_MAX_CMDS ? dl->count : GPU_DL_MAX_CMDS;
 for (uint32_t i = 0; i < n; i++) {
  const struct gpu_cmd *c = &dl->cmds[i];
  int clip = (c->flags & GPU_CMD_FLAG_CLIP) != 0;
  if (!mesa_gl_apply_scissor(clip, c->cx0, c->cy0, c->cx1, c->cy1, ox)) continue;
  switch (c->type) {
   case GPU_CMD_BG_MESH:
    mesa_gl_draw_bg_mesh(c->p0, c->x + ox, c->y, c->w, c->h);
    break;
   case GPU_CMD_RECT:
    mesa_gl_draw_rect(c->x + ox, c->y, c->w, c->h, c->c0);
    break;
   case GPU_CMD_RR_GRAD: {
    float bw = (float)c->p0 * 0.1f;
    if (g_mesa_gl.gradient_texture || !g_mesa_gl.prog_grad) {
     mesa_gl_draw_ramp(c->x + ox, c->y, c->w, c->h, (float)c->r, c->c0, c->c1, c->c2, bw);
    } else {
     static const float quad[8] = { 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f };
     int x = c->x + ox, y = c->y, w = c->w, h = c->h;
     float nx = (2.0f * x) / g_mesa_gl.width - 1.0f;
     float ny = 1.0f - (2.0f * (y + h)) / g_mesa_gl.height;
     float nw = (2.0f * w) / g_mesa_gl.width;
     float nh = (2.0f * h) / g_mesa_gl.height;
     g_mesa_gl.glUseProgram(g_mesa_gl.prog_grad);
     g_mesa_gl.glUniform4f(g_mesa_gl.loc_grad_rect, nx, ny, nw, nh);
     g_mesa_gl.glUniform4f(g_mesa_gl.loc_grad_top,
                           ((c->c0 >> 16) & 0xff) / 255.0f, ((c->c0 >> 8) & 0xff) / 255.0f,
                           (c->c0 & 0xff) / 255.0f, ((c->c0 >> 24) & 0xff) / 255.0f);
     g_mesa_gl.glUniform4f(g_mesa_gl.loc_grad_bot,
                           ((c->c1 >> 16) & 0xff) / 255.0f, ((c->c1 >> 8) & 0xff) / 255.0f,
                           (c->c1 & 0xff) / 255.0f, ((c->c1 >> 24) & 0xff) / 255.0f);
     g_mesa_gl.glUniform4f(g_mesa_gl.loc_grad_brd,
                           ((c->c2 >> 16) & 0xff) / 255.0f, ((c->c2 >> 8) & 0xff) / 255.0f,
                           (c->c2 & 0xff) / 255.0f, ((c->c2 >> 24) & 0xff) / 255.0f);
     g_mesa_gl.glUniform4f(g_mesa_gl.loc_grad_params, (float)w, (float)h, (float)c->r, bw);
     g_mesa_gl.glEnableVertexAttribArray(0);
     g_mesa_gl.glVertexAttribPointer(0, 2, 0x1406, 0, 0, quad);
     g_mesa_gl.glDrawArrays(0x0005, 0, 4);
    }
    break;
   }
   case GPU_CMD_SHADOW:
    mesa_gl_draw_shadow(c->x + ox, c->y, c->w, c->h, (float)c->r, (float)c->p0,
                        ((c->c0 >> 24) & 0xff) / 255.0f);
    break;
   case GPU_CMD_LINE:
    mesa_gl_draw_line_px(c->x + ox, c->y, c->w + ox, c->h, c->c0);
    break;
   case GPU_CMD_TEXT:
    if (c->text_off <= GPU_DL_TEXT_CAP && c->text_len <= GPU_DL_TEXT_CAP - c->text_off)
     mesa_gl_draw_text_dl(c->x + ox, c->y, dl->text + c->text_off, c->text_len, c->p0, c->c0);
    break;
   case GPU_CMD_IMAGE:
    mesa_gl_draw_image(c->p0, c->x + ox, c->y, c->w, c->h, c->c0 ? c->c0 : 0xffffffffU);
    break;
   case GPU_CMD_BLUR: {
    int x = c->x + ox, y = c->y, w = c->w, h = c->h;
    if (g_mesa_gl.gradient_texture || !g_mesa_gl.prog_blur || w <= 0 || h <= 0) {
     mesa_gl_draw_ramp(x, y, w, h, (float)c->r, c->c0, c->c0, c->c1, 1.5f);
    } else {
     static const float quad[8] = { 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f };
     int slot = c->p0;
     int has_tex = (slot >= 0 && slot < MESA_IMG_TEX_SLOTS && g_mesa_gl.ui_img_w[slot] > 0);
     float nx = (2.0f * x) / g_mesa_gl.width - 1.0f;
     float ny = 1.0f - (2.0f * (y + h)) / g_mesa_gl.height;
     float nw = (2.0f * w) / g_mesa_gl.width;
     float nh = (2.0f * h) / g_mesa_gl.height;
     g_mesa_gl.glUseProgram(g_mesa_gl.prog_blur);
     g_mesa_gl.glUniform4f(g_mesa_gl.loc_blur_rect, nx, ny, nw, nh);
     g_mesa_gl.glUniform4f(g_mesa_gl.loc_blur_uv,
                           (float)x / g_mesa_gl.width, (float)y / g_mesa_gl.height,
                           (float)w / g_mesa_gl.width, (float)h / g_mesa_gl.height);
     if (has_tex) {
      g_mesa_gl.glActiveTexture(0x84C0);
      g_mesa_gl.glBindTexture(0x0DE1, g_mesa_gl.ui_img_tex[slot]);
      g_mesa_gl.glUniform1i(g_mesa_gl.loc_blur_samp, 0);
      g_mesa_gl.glUniform4f(g_mesa_gl.loc_blur_texel,
                            3.5f / (float)g_mesa_gl.ui_img_w[slot],
                            3.5f / (float)g_mesa_gl.ui_img_h[slot], 1.0f, 0.0f);
     } else {
      g_mesa_gl.glUniform4f(g_mesa_gl.loc_blur_texel, 0.0f, 0.0f, 0.0f, 0.0f);
     }
     g_mesa_gl.glUniform4f(g_mesa_gl.loc_blur_tint,
                           ((c->c0 >> 16) & 0xff) / 255.0f, ((c->c0 >> 8) & 0xff) / 255.0f,
                           (c->c0 & 0xff) / 255.0f, ((c->c0 >> 24) & 0xff) / 255.0f);
     g_mesa_gl.glUniform4f(g_mesa_gl.loc_blur_rim,
                           ((c->c1 >> 16) & 0xff) / 255.0f, ((c->c1 >> 8) & 0xff) / 255.0f,
                           (c->c1 & 0xff) / 255.0f, ((c->c1 >> 24) & 0xff) / 255.0f);
     g_mesa_gl.glUniform4f(g_mesa_gl.loc_blur_params, (float)w, (float)h, (float)c->r, 1.5f);
     g_mesa_gl.glEnableVertexAttribArray(0);
     g_mesa_gl.glVertexAttribPointer(0, 2, 0x1406, 0, 0, quad);
     g_mesa_gl.glDrawArrays(0x0005, 0, 4);
    }
    break;
   }
   default:
    break;
  }
  mesa_gl_clear_scissor(clip);
 }
}
#endif

#endif
