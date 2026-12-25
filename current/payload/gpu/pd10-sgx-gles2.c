/* SPDX-License-Identifier: MIT */
/* Hardware-backed EGL 1.4 + OpenGL ES 2.0 runtime for PD10 SGX531 (Faza 4).
 *
 * Bridges standard Khronos EGL/GLES2 calls directly onto /dev/dri/renderD128
 * using the proven PD10 SGX531 DRM uAPI (BO_CREATE/READ/WRITE, CTX_CREATE,
 * FRAME with blend & texture support, VBO, FBO). Zero external dependencies.
 */
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif

#include <errno.h>
#include <stdio.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "include/EGL/egl.h"
#include "include/GLES2/gl2.h"
#include "../module/pd10-sgx-uapi.h"

struct pd10_drm_gem_close_gl {
	uint32_t handle;
	uint32_t pad;
};
#define PD10_GL_DRM_GEM_CLOSE _IOW('d', 0x09, struct pd10_drm_gem_close_gl)

#define MAX_SHADERS  16
#define MAX_PROGRAMS 8
#define MAX_BUFFERS  16
#define MAX_TEXTURES 16
#define MAX_FBOS     8

struct gl_shader {
	int used;
	GLenum type;
	int compiled;
	char source[512];
	char log[128];
};

struct gl_program {
	int used;
	int linked;
	GLuint vs;
	GLuint fs;
	char attrib_name[32];
	char uniform_name[32];
	char mvp_name[32];
	int has_mvp;
	float uniform_rgba[4];
	float uniform_mvp[16];
};

struct gl_buffer {
	int used;
	uint8_t *data;
	size_t size;
};

struct gl_texture {
	int used;
	uint32_t handle;
	uint32_t width;
	uint32_t height;
	uint32_t bo_bytes;
};

struct gl_fbo {
	int used;
	GLuint color_tex;
};

struct egl_display_impl {
	int fd;
	int initialized;
	uint32_t caps_flags;
};

struct egl_surface_impl {
	struct egl_display_impl *dpy;
	uint32_t handle;
	uint32_t width;
	uint32_t height;
	uint32_t bo_bytes;
};

struct egl_context_impl {
	struct egl_display_impl *dpy;
	uint32_t drm_ctx_id;
};

static struct egl_display_impl g_dpy = { .fd = -1, .initialized = 0, .caps_flags = 0 };
static struct egl_surface_impl *g_cur_surf = NULL;
static struct egl_context_impl *g_cur_ctx = NULL;
static EGLint g_egl_err = EGL_SUCCESS;
static GLenum g_gl_err = GL_NO_ERROR;

static struct gl_shader g_shaders[MAX_SHADERS];
static struct gl_program g_programs[MAX_PROGRAMS];
static struct gl_buffer g_buffers[MAX_BUFFERS];
static struct gl_texture g_textures[MAX_TEXTURES];
static struct gl_fbo g_fbos[MAX_FBOS];

static GLuint g_cur_program = 0;
static GLuint g_bound_vbo = 0;
static GLuint g_bound_ibo = 0;
static GLuint g_bound_tex = 0;
static GLuint g_bound_fbo = 0;
static int g_blend_enabled = 0;
static int g_depth_test_enabled = 0;
static GLenum g_depth_func = GL_LESS;
static float g_clear_rgba[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
static int g_attrib_enabled = 0;
static GLint g_attrib_size = 2;
static GLsizei g_attrib_stride = 0;
static const void *g_attrib_ptr = NULL;
static GLuint g_attrib_vbo = 0;

struct gles2_ta_bo {
	uint32_t handle;
	uint32_t gpu_va;
	uint32_t size;
};
static struct gles2_ta_bo g_ta_bo = { 0, 0, 0 };

static void close_bo(int fd, uint32_t handle)
{
	struct pd10_drm_gem_close_gl cl;

	if (fd < 0 || !handle)
		return;
	memset(&cl, 0, sizeof cl);
	cl.handle = handle;
	(void)ioctl(fd, PD10_GL_DRM_GEM_CLOSE, &cl);
}

static uint32_t surface_bo_bytes(uint32_t w, uint32_t h)
{
	uint32_t rows = (h + 15U) / 16U;

	return w * rows * 16U * 4U + 4096U;
}

static uint32_t clamp_u8_f(float v)
{
	if (v <= 0.0f)
		return 0U;
	if (v >= 1.0f)
		return 255U;
	return (uint32_t)(v * 255.0f + 0.5f);
}

static uint32_t pack_rgb24(const float c[4])
{
	return (clamp_u8_f(c[0]) << 16) | (clamp_u8_f(c[1]) << 8) | clamp_u8_f(c[2]);
}

static int parse_decl_name(const char *src, const char *kw, char *out, size_t out_sz)
{
	const char *p = strstr(src, kw);
	const char *id_start;
	size_t len;

	if (!p)
		return 0;
	p += strlen(kw);
	while (*p == ' ' || *p == '\t' || *p == '\n')
		p++;
	/* skip type token (e.g. vec2, vec4) */
	while (*p && *p != ' ' && *p != '\t' && *p != '\n' && *p != ';')
		p++;
	while (*p == ' ' || *p == '\t' || *p == '\n')
		p++;
	id_start = p;
	while ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
	       (*p >= '0' && *p <= '9') || *p == '_')
		p++;
	len = (size_t)(p - id_start);
	if (!len || len >= out_sz)
		return 0;
	memcpy(out, id_start, len);
	out[len] = '\0';
	return 1;
}

static uint32_t ndc_to_px(float ndc, uint32_t dim)
{
	float v = (ndc + 1.0f) * 0.5f * (float)dim;

	if (v <= 0.0f)
		return 0U;
	if (v >= (float)dim)
		return dim;
	return (uint32_t)(v + 0.5f);
}

static void gles2_ta_reset_scene(void);
static int gles2_ta_flush_scene(void);

static void reset_gl_state(int fd)
{
	int i;

	for (i = 0; i < MAX_BUFFERS; i++) {
		free(g_buffers[i].data);
		memset(&g_buffers[i], 0, sizeof g_buffers[i]);
	}
	for (i = 0; i < MAX_TEXTURES; i++) {
		if (g_textures[i].used && g_textures[i].handle)
			close_bo(fd, g_textures[i].handle);
		memset(&g_textures[i], 0, sizeof g_textures[i]);
	}
	if (g_ta_bo.handle) {
		close_bo(fd, g_ta_bo.handle);
		memset(&g_ta_bo, 0, sizeof g_ta_bo);
	}
	memset(g_shaders, 0, sizeof g_shaders);
	memset(g_programs, 0, sizeof g_programs);
	memset(g_fbos, 0, sizeof g_fbos);
	g_cur_program = 0;
	g_bound_vbo = 0;
	g_bound_ibo = 0;
	g_bound_tex = 0;
	g_bound_fbo = 0;
	g_blend_enabled = 0;
	g_depth_test_enabled = 0;
	g_depth_func = GL_LESS;
	g_attrib_enabled = 0;
	g_attrib_ptr = NULL;
	g_attrib_vbo = 0;
	g_gl_err = GL_NO_ERROR;
	gles2_ta_reset_scene();
}

/* ---------------- EGL 1.4 ---------------- */

EGLint eglGetError(void)
{
	EGLint e = g_egl_err;

	g_egl_err = EGL_SUCCESS;
	return e;
}

EGLDisplay eglGetDisplay(EGLNativeDisplayType display_id)
{
	(void)display_id;
	return (EGLDisplay)&g_dpy;
}

EGLBoolean eglInitialize(EGLDisplay dpy, EGLint *major, EGLint *minor)
{
	struct pd10_sgx_caps caps;
	const char *dev = getenv("PD10_DRM_DEVICE");
	int fd;

	if (dpy != (EGLDisplay)&g_dpy) {
		g_egl_err = EGL_BAD_DISPLAY;
		return EGL_FALSE;
	}
	if (!dev || !dev[0])
		dev = "/dev/dri/renderD128";
	fd = open(dev, O_RDWR | O_CLOEXEC);
	if (fd < 0) {
		g_egl_err = EGL_NOT_INITIALIZED;
		return EGL_FALSE;
	}
	memset(&caps, 0, sizeof caps);
	caps.version = PD10_SGX_ABI;
	if (ioctl(fd, DRM_IOCTL_PD10_SGX_GET_CAPS, &caps) != 0 ||
	    !(caps.flags & PD10_SGX_CAP_FRAME)) {
		close(fd);
		g_egl_err = EGL_NOT_INITIALIZED;
		return EGL_FALSE;
	}
	g_dpy.fd = fd;
	g_dpy.initialized = 1;
	g_dpy.caps_flags = caps.flags;
	if (major)
		*major = 1;
	if (minor)
		*minor = 4;
	g_egl_err = EGL_SUCCESS;
	return EGL_TRUE;
}

EGLBoolean eglTerminate(EGLDisplay dpy)
{
	if (dpy != (EGLDisplay)&g_dpy) {
		g_egl_err = EGL_BAD_DISPLAY;
		return EGL_FALSE;
	}
	reset_gl_state(g_dpy.fd);
	if (g_dpy.fd >= 0) {
		close(g_dpy.fd);
		g_dpy.fd = -1;
	}
	g_dpy.initialized = 0;
	g_cur_surf = NULL;
	g_cur_ctx = NULL;
	g_egl_err = EGL_SUCCESS;
	return EGL_TRUE;
}

EGLBoolean eglBindAPI(EGLenum api)
{
	if (api != EGL_OPENGL_ES_API) {
		g_egl_err = EGL_BAD_PARAMETER;
		return EGL_FALSE;
	}
	g_egl_err = EGL_SUCCESS;
	return EGL_TRUE;
}

EGLBoolean eglChooseConfig(EGLDisplay dpy, const EGLint *attrib_list,
			   EGLConfig *configs, EGLint config_size,
			   EGLint *num_config)
{
	static int dummy_cfg = 1;

	(void)attrib_list;
	if (dpy != (EGLDisplay)&g_dpy || !g_dpy.initialized || !num_config) {
		g_egl_err = EGL_BAD_PARAMETER;
		return EGL_FALSE;
	}
	if (configs && config_size > 0)
		configs[0] = (EGLConfig)&dummy_cfg;
	*num_config = 1;
	g_egl_err = EGL_SUCCESS;
	return EGL_TRUE;
}

EGLSurface eglCreatePbufferSurface(EGLDisplay dpy, EGLConfig config,
				   const EGLint *attrib_list)
{
	uint32_t w = 64U, h = 64U, bytes;
	struct drm_pd10_sgx_bo_create bo;
	struct egl_surface_impl *s;

	(void)config;
	if (dpy != (EGLDisplay)&g_dpy || !g_dpy.initialized) {
		g_egl_err = EGL_BAD_DISPLAY;
		return EGL_NO_SURFACE;
	}
	if (attrib_list) {
		const EGLint *p = attrib_list;

		while (p[0] != EGL_NONE) {
			if (p[0] == EGL_WIDTH && p[1] > 0)
				w = (uint32_t)p[1];
			else if (p[0] == EGL_HEIGHT && p[1] > 0)
				h = (uint32_t)p[1];
			p += 2;
		}
	}
	if (w < 64U || w > 1024U || (w & 31U) || h < 64U || h > 600U) {
		g_egl_err = EGL_BAD_ATTRIBUTE;
		return EGL_NO_SURFACE;
	}
	bytes = surface_bo_bytes(w, h);
	memset(&bo, 0, sizeof bo);
	bo.size = bytes;
	if (ioctl(g_dpy.fd, DRM_IOCTL_PD10_SGX_BO_CREATE, &bo) != 0) {
		g_egl_err = EGL_BAD_ALLOC;
		return EGL_NO_SURFACE;
	}
	s = (struct egl_surface_impl *)calloc(1, sizeof *s);
	if (!s) {
		close_bo(g_dpy.fd, bo.handle);
		g_egl_err = EGL_BAD_ALLOC;
		return EGL_NO_SURFACE;
	}
	s->dpy = &g_dpy;
	s->handle = bo.handle;
	s->width = w;
	s->height = h;
	s->bo_bytes = bo.actual_size;
	g_egl_err = EGL_SUCCESS;
	return (EGLSurface)s;
}

EGLBoolean eglDestroySurface(EGLDisplay dpy, EGLSurface surface)
{
	struct egl_surface_impl *s = (struct egl_surface_impl *)surface;

	if (dpy != (EGLDisplay)&g_dpy || !s) {
		g_egl_err = EGL_BAD_SURFACE;
		return EGL_FALSE;
	}
	if (g_cur_surf == s)
		g_cur_surf = NULL;
	close_bo(g_dpy.fd, s->handle);
	free(s);
	g_egl_err = EGL_SUCCESS;
	return EGL_TRUE;
}

EGLContext eglCreateContext(EGLDisplay dpy, EGLConfig config,
			    EGLContext share_context,
			    const EGLint *attrib_list)
{
	struct egl_context_impl *c;
	struct drm_pd10_sgx_ctx dctx;

	(void)config;
	(void)share_context;
	(void)attrib_list;
	if (dpy != (EGLDisplay)&g_dpy || !g_dpy.initialized) {
		g_egl_err = EGL_BAD_DISPLAY;
		return EGL_NO_CONTEXT;
	}
	c = (struct egl_context_impl *)calloc(1, sizeof *c);
	if (!c) {
		g_egl_err = EGL_BAD_ALLOC;
		return EGL_NO_CONTEXT;
	}
	c->dpy = &g_dpy;
	if (g_dpy.caps_flags & PD10_CAP_CTX_QUEUE) {
		memset(&dctx, 0, sizeof dctx);
		dctx.version = PD10_SGX_ABI;
		if (ioctl(g_dpy.fd, DRM_IOCTL_PD10_SGX_CTX_CREATE, &dctx) == 0)
			c->drm_ctx_id = dctx.ctx_id;
	}
	g_egl_err = EGL_SUCCESS;
	return (EGLContext)c;
}

EGLBoolean eglDestroyContext(EGLDisplay dpy, EGLContext ctx)
{
	struct egl_context_impl *c = (struct egl_context_impl *)ctx;

	if (dpy != (EGLDisplay)&g_dpy || !c) {
		g_egl_err = EGL_BAD_CONTEXT;
		return EGL_FALSE;
	}
	if (c->drm_ctx_id && g_dpy.fd >= 0) {
		struct drm_pd10_sgx_ctx dctx;

		memset(&dctx, 0, sizeof dctx);
		dctx.version = PD10_SGX_ABI;
		dctx.ctx_id = c->drm_ctx_id;
		(void)ioctl(g_dpy.fd, DRM_IOCTL_PD10_SGX_CTX_DESTROY, &dctx);
	}
	if (g_cur_ctx == c)
		g_cur_ctx = NULL;
	free(c);
	g_egl_err = EGL_SUCCESS;
	return EGL_TRUE;
}

EGLBoolean eglMakeCurrent(EGLDisplay dpy, EGLSurface draw, EGLSurface read,
			  EGLContext ctx)
{
	(void)read;
	if (dpy != (EGLDisplay)&g_dpy) {
		g_egl_err = EGL_BAD_DISPLAY;
		return EGL_FALSE;
	}
	g_cur_surf = (struct egl_surface_impl *)draw;
	g_cur_ctx = (struct egl_context_impl *)ctx;
	g_egl_err = EGL_SUCCESS;
	return EGL_TRUE;
}

/* ---------------- OpenGL ES 2.0 ---------------- */

GLenum glGetError(void)
{
	GLenum e = g_gl_err;

	g_gl_err = GL_NO_ERROR;
	return e;
}

const GLubyte *glGetString(GLenum name)
{
	switch (name) {
	case GL_VENDOR:
		return (const GLubyte *)"PD10 Open SGX";
	case GL_RENDERER:
		return (const GLubyte *)"PowerVR SGX531 (PD10 Open Stack)";
	case GL_VERSION:
		return (const GLubyte *)"OpenGL ES 2.0 PD10-SGX531";
	default:
		g_gl_err = GL_INVALID_ENUM;
		return NULL;
	}
}

void glViewport(GLint x, GLint y, GLsizei width, GLsizei height)
{
	(void)x;
	(void)y;
	if (width < 0 || height < 0)
		g_gl_err = GL_INVALID_VALUE;
}

void glEnable(GLenum cap)
{
	if (cap == GL_BLEND)
		g_blend_enabled = 1;
	else if (cap == GL_DEPTH_TEST)
		g_depth_test_enabled = 1;
}

void glDisable(GLenum cap)
{
	if (cap == GL_BLEND)
		g_blend_enabled = 0;
	else if (cap == GL_DEPTH_TEST)
		g_depth_test_enabled = 0;
}

void glDepthFunc(GLenum func)
{
	if (func == GL_NEVER || func == GL_LESS || func == GL_EQUAL ||
	    func == GL_LEQUAL || func == GL_GREATER || func == GL_NOTEQUAL ||
	    func == GL_GEQUAL || func == GL_ALWAYS)
		g_depth_func = func;
	else
		g_gl_err = GL_INVALID_ENUM;
}

void glBlendFunc(GLenum sfactor, GLenum dfactor)
{
	(void)sfactor;
	(void)dfactor;
}

void glClearColor(GLclampf red, GLclampf green, GLclampf blue, GLclampf alpha)
{
	g_clear_rgba[0] = red;
	g_clear_rgba[1] = green;
	g_clear_rgba[2] = blue;
	g_clear_rgba[3] = alpha;
}

void glClear(GLbitfield mask)
{
	(void)mask;
	gles2_ta_reset_scene();
}

void glFinish(void)
{
	if (!gles2_ta_flush_scene())
		g_gl_err = GL_INVALID_OPERATION;
}

GLuint glCreateShader(GLenum type)
{
	int i;

	if (type != GL_VERTEX_SHADER && type != GL_FRAGMENT_SHADER) {
		g_gl_err = GL_INVALID_ENUM;
		return 0;
	}
	for (i = 0; i < MAX_SHADERS; i++) {
		if (!g_shaders[i].used) {
			memset(&g_shaders[i], 0, sizeof g_shaders[i]);
			g_shaders[i].used = 1;
			g_shaders[i].type = type;
			return (GLuint)(i + 1);
		}
	}
	g_gl_err = GL_OUT_OF_MEMORY;
	return 0;
}

void glShaderSource(GLuint shader, GLsizei count, const GLchar *const *string,
		    const GLint *length)
{
	size_t pos = 0;
	GLsizei i;

	if (!shader || shader > MAX_SHADERS || !g_shaders[shader - 1].used ||
	    count <= 0 || !string) {
		g_gl_err = GL_INVALID_VALUE;
		return;
	}
	g_shaders[shader - 1].source[0] = '\0';
	for (i = 0; i < count; i++) {
		const char *s = string[i] ? string[i] : "";
		size_t n = (length && length[i] >= 0) ? (size_t)length[i] : strlen(s);

		if (pos + n >= sizeof g_shaders[shader - 1].source)
			n = sizeof g_shaders[shader - 1].source - 1U - pos;
		memcpy(g_shaders[shader - 1].source + pos, s, n);
		pos += n;
	}
	g_shaders[shader - 1].source[pos] = '\0';
}

void glCompileShader(GLuint shader)
{
	struct gl_shader *sh;

	if (!shader || shader > MAX_SHADERS || !g_shaders[shader - 1].used) {
		g_gl_err = GL_INVALID_VALUE;
		return;
	}
	sh = &g_shaders[shader - 1];
	if (strstr(sh->source, "main") != NULL) {
		sh->compiled = 1;
		sh->log[0] = '\0';
	} else {
		sh->compiled = 0;
		strcpy(sh->log, "missing main()");
	}
}

void glGetShaderiv(GLuint shader, GLenum pname, GLint *params)
{
	if (!shader || shader > MAX_SHADERS || !g_shaders[shader - 1].used || !params) {
		g_gl_err = GL_INVALID_VALUE;
		return;
	}
	if (pname == GL_COMPILE_STATUS)
		*params = g_shaders[shader - 1].compiled ? GL_TRUE : GL_FALSE;
	else
		g_gl_err = GL_INVALID_ENUM;
}

void glGetShaderInfoLog(GLuint shader, GLsizei bufSize, GLsizei *length,
			GLchar *infoLog)
{
	const char *log;
	size_t n;

	if (!shader || shader > MAX_SHADERS || !g_shaders[shader - 1].used || bufSize <= 0 || !infoLog)
		return;
	log = g_shaders[shader - 1].log;
	n = strlen(log);
	if (n >= (size_t)bufSize)
		n = (size_t)bufSize - 1U;
	memcpy(infoLog, log, n);
	infoLog[n] = '\0';
	if (length)
		*length = (GLsizei)n;
}

void glDeleteShader(GLuint shader)
{
	if (shader && shader <= MAX_SHADERS)
		memset(&g_shaders[shader - 1], 0, sizeof g_shaders[shader - 1]);
}

GLuint glCreateProgram(void)
{
	int i;

	for (i = 0; i < MAX_PROGRAMS; i++) {
		if (!g_programs[i].used) {
			memset(&g_programs[i], 0, sizeof g_programs[i]);
			g_programs[i].used = 1;
			g_programs[i].uniform_rgba[0] = 1.0f;
			g_programs[i].uniform_rgba[3] = 1.0f;
			g_programs[i].uniform_mvp[0] = 1.0f;
			g_programs[i].uniform_mvp[5] = 1.0f;
			g_programs[i].uniform_mvp[10] = 1.0f;
			g_programs[i].uniform_mvp[15] = 1.0f;
			return (GLuint)(i + 1);
		}
	}
	g_gl_err = GL_OUT_OF_MEMORY;
	return 0;
}

void glAttachShader(GLuint program, GLuint shader)
{
	if (!program || program > MAX_PROGRAMS || !g_programs[program - 1].used ||
	    !shader || shader > MAX_SHADERS || !g_shaders[shader - 1].used) {
		g_gl_err = GL_INVALID_VALUE;
		return;
	}
	if (g_shaders[shader - 1].type == GL_VERTEX_SHADER)
		g_programs[program - 1].vs = shader;
	else
		g_programs[program - 1].fs = shader;
}

void glLinkProgram(GLuint program)
{
	struct gl_program *pr;

	if (!program || program > MAX_PROGRAMS || !g_programs[program - 1].used) {
		g_gl_err = GL_INVALID_VALUE;
		return;
	}
	pr = &g_programs[program - 1];
	if (!pr->vs || !pr->fs ||
	    !g_shaders[pr->vs - 1].compiled || !g_shaders[pr->fs - 1].compiled) {
		pr->linked = 0;
		return;
	}
	if (!parse_decl_name(g_shaders[pr->vs - 1].source, "attribute",
			     pr->attrib_name, sizeof pr->attrib_name))
		strcpy(pr->attrib_name, "pos");
	pr->has_mvp = parse_decl_name(g_shaders[pr->vs - 1].source, "uniform",
				      pr->mvp_name, sizeof pr->mvp_name);
	if (!parse_decl_name(g_shaders[pr->fs - 1].source, "uniform",
			     pr->uniform_name, sizeof pr->uniform_name))
		strcpy(pr->uniform_name, "rgba");
	pr->linked = 1;
}

void glGetProgramiv(GLuint program, GLenum pname, GLint *params)
{
	if (!program || program > MAX_PROGRAMS || !g_programs[program - 1].used || !params) {
		g_gl_err = GL_INVALID_VALUE;
		return;
	}
	if (pname == GL_LINK_STATUS)
		*params = g_programs[program - 1].linked ? GL_TRUE : GL_FALSE;
	else
		g_gl_err = GL_INVALID_ENUM;
}

void glUseProgram(GLuint program)
{
	if (program > MAX_PROGRAMS || (program && !g_programs[program - 1].linked)) {
		g_gl_err = GL_INVALID_OPERATION;
		return;
	}
	g_cur_program = program;
}

void glDeleteProgram(GLuint program)
{
	if (program && program <= MAX_PROGRAMS) {
		if (g_cur_program == program)
			g_cur_program = 0;
		memset(&g_programs[program - 1], 0, sizeof g_programs[program - 1]);
	}
}

GLint glGetAttribLocation(GLuint program, const GLchar *name)
{
	if (!program || program > MAX_PROGRAMS || !g_programs[program - 1].linked || !name)
		return -1;
	return strcmp(g_programs[program - 1].attrib_name, name) == 0 ? 0 : -1;
}

GLint glGetUniformLocation(GLuint program, const GLchar *name)
{
	if (!program || program > MAX_PROGRAMS || !g_programs[program - 1].linked || !name)
		return -1;
	if (strcmp(g_programs[program - 1].uniform_name, name) == 0)
		return 0;
	if (g_programs[program - 1].has_mvp &&
	    strcmp(g_programs[program - 1].mvp_name, name) == 0)
		return 1;
	return -1;
}

void glUniform4f(GLint location, GLfloat v0, GLfloat v1, GLfloat v2, GLfloat v3)
{
	if (location != 0 || !g_cur_program) {
		g_gl_err = GL_INVALID_OPERATION;
		return;
	}
	g_programs[g_cur_program - 1].uniform_rgba[0] = v0;
	g_programs[g_cur_program - 1].uniform_rgba[1] = v1;
	g_programs[g_cur_program - 1].uniform_rgba[2] = v2;
	g_programs[g_cur_program - 1].uniform_rgba[3] = v3;
}

void glUniformMatrix4fv(GLint location, GLsizei count, GLboolean transpose,
			const GLfloat *value)
{
	if (location != 1 || count != 1 || transpose != GL_FALSE ||
	    !value || !g_cur_program) {
		g_gl_err = GL_INVALID_OPERATION;
		return;
	}
	memcpy(g_programs[g_cur_program - 1].uniform_mvp, value, 16U * sizeof(GLfloat));
}

/* ---------------- VBOs ---------------- */

void glGenBuffers(GLsizei n, GLuint *buffers)
{
	GLsizei k;
	int i;

	if (n < 0 || !buffers) {
		g_gl_err = GL_INVALID_VALUE;
		return;
	}
	for (k = 0; k < n; k++) {
		buffers[k] = 0;
		for (i = 0; i < MAX_BUFFERS; i++) {
			if (!g_buffers[i].used) {
				g_buffers[i].used = 1;
				buffers[k] = (GLuint)(i + 1);
				break;
			}
		}
	}
}

void glDeleteBuffers(GLsizei n, const GLuint *buffers)
{
	GLsizei k;

	if (n < 0 || !buffers)
		return;
	for (k = 0; k < n; k++) {
		GLuint id = buffers[k];

		if (id && id <= MAX_BUFFERS) {
			if (g_bound_vbo == id)
				g_bound_vbo = 0;
			if (g_bound_ibo == id)
				g_bound_ibo = 0;
			free(g_buffers[id - 1].data);
			memset(&g_buffers[id - 1], 0, sizeof g_buffers[id - 1]);
		}
	}
}

void glBindBuffer(GLenum target, GLuint buffer)
{
	if (target == GL_ARRAY_BUFFER) {
		g_bound_vbo = buffer;
	} else if (target == GL_ELEMENT_ARRAY_BUFFER) {
		g_bound_ibo = buffer;
	} else {
		g_gl_err = GL_INVALID_ENUM;
	}
}

void glBufferData(GLenum target, GLsizeiptr size, const void *data, GLenum usage)
{
	struct gl_buffer *b;
	uint8_t *copy;
	GLuint bound = 0;

	(void)usage;
	if (target == GL_ARRAY_BUFFER)
		bound = g_bound_vbo;
	else if (target == GL_ELEMENT_ARRAY_BUFFER)
		bound = g_bound_ibo;
	else {
		g_gl_err = GL_INVALID_ENUM;
		return;
	}
	if (!bound || bound > MAX_BUFFERS || size < 0) {
		g_gl_err = GL_INVALID_OPERATION;
		return;
	}
	b = &g_buffers[bound - 1];
	copy = size ? (uint8_t *)malloc((size_t)size) : NULL;
	if (size && !copy) {
		g_gl_err = GL_OUT_OF_MEMORY;
		return;
	}
	if (copy && data)
		memcpy(copy, data, (size_t)size);
	free(b->data);
	b->data = copy;
	b->size = (size_t)size;
}

void glEnableVertexAttribArray(GLuint index)
{
	if (index == 0)
		g_attrib_enabled = 1;
}

void glDisableVertexAttribArray(GLuint index)
{
	if (index == 0)
		g_attrib_enabled = 0;
}

void glVertexAttribPointer(GLuint index, GLint size, GLenum type,
			   GLboolean normalized, GLsizei stride,
			   const void *pointer)
{
	(void)normalized;
	if (index != 0 || size < 2 || size > 4 || type != GL_FLOAT || stride < 0) {
		g_gl_err = GL_INVALID_VALUE;
		return;
	}
	g_attrib_size = size;
	g_attrib_stride = stride;
	g_attrib_ptr = pointer;
	g_attrib_vbo = g_bound_vbo;
}

/* ---------------- Textures & FBOs (GEM BO backed) ---------------- */

void glGenTextures(GLsizei n, GLuint *textures)
{
	GLsizei k;
	int i;

	if (n < 0 || !textures) {
		g_gl_err = GL_INVALID_VALUE;
		return;
	}
	for (k = 0; k < n; k++) {
		textures[k] = 0;
		for (i = 0; i < MAX_TEXTURES; i++) {
			if (!g_textures[i].used) {
				memset(&g_textures[i], 0, sizeof g_textures[i]);
				g_textures[i].used = 1;
				textures[k] = (GLuint)(i + 1);
				break;
			}
		}
	}
}

void glDeleteTextures(GLsizei n, const GLuint *textures)
{
	GLsizei k;

	if (n < 0 || !textures)
		return;
	for (k = 0; k < n; k++) {
		GLuint id = textures[k];

		if (id && id <= MAX_TEXTURES) {
			if (g_bound_tex == id)
				g_bound_tex = 0;
			close_bo(g_dpy.fd, g_textures[id - 1].handle);
			memset(&g_textures[id - 1], 0, sizeof g_textures[id - 1]);
		}
	}
}

void glBindTexture(GLenum target, GLuint texture)
{
	if (target != GL_TEXTURE_2D) {
		g_gl_err = GL_INVALID_ENUM;
		return;
	}
	g_bound_tex = texture;
}

void glTexImage2D(GLenum target, GLint level, GLint internalformat,
		  GLsizei width, GLsizei height, GLint border, GLenum format,
		  GLenum type, const void *pixels)
{
	struct gl_texture *t;
	struct drm_pd10_sgx_bo_create bo;
	uint32_t bytes;

	(void)internalformat;
	if (target != GL_TEXTURE_2D || level != 0 || border != 0 ||
	    format != GL_RGBA || type != GL_UNSIGNED_BYTE ||
	    width < 64 || width > 1024 || (width & 31) || height < 64 || height > 600 ||
	    !g_bound_tex || g_bound_tex > MAX_TEXTURES || g_dpy.fd < 0) {
		g_gl_err = GL_INVALID_VALUE;
		return;
	}
	t = &g_textures[g_bound_tex - 1];
	if (t->handle) {
		close_bo(g_dpy.fd, t->handle);
		t->handle = 0;
	}
	bytes = surface_bo_bytes((uint32_t)width, (uint32_t)height);
	memset(&bo, 0, sizeof bo);
	bo.size = bytes;
	if (ioctl(g_dpy.fd, DRM_IOCTL_PD10_SGX_BO_CREATE, &bo) != 0) {
		g_gl_err = GL_OUT_OF_MEMORY;
		return;
	}
	t->handle = bo.handle;
	t->width = (uint32_t)width;
	t->height = (uint32_t)height;
	t->bo_bytes = bo.actual_size;

	if (pixels) {
		size_t count = (size_t)width * (size_t)height;
		uint32_t *bgra = (uint32_t *)malloc(count * sizeof(uint32_t));
		const uint8_t *src = (const uint8_t *)pixels;
		struct pd10_sgx_upload up;
		size_t i;

		if (!bgra) {
			g_gl_err = GL_OUT_OF_MEMORY;
			return;
		}
		for (i = 0; i < count; i++) {
			bgra[i] = ((uint32_t)src[4 * i + 3] << 24) |
				  ((uint32_t)src[4 * i + 0] << 16) |
				  ((uint32_t)src[4 * i + 1] << 8) |
				  (uint32_t)src[4 * i + 2];
		}
		memset(&up, 0, sizeof up);
		up.version = PD10_SGX_ABI;
		up.handle = t->handle;
		up.offset = 0U;
		up.size = (uint32_t)(count * sizeof(uint32_t));
		up.user_ptr = (uint64_t)(uintptr_t)bgra;
		if (ioctl(g_dpy.fd, DRM_IOCTL_PD10_SGX_BO_WRITE, &up) != 0)
			g_gl_err = GL_INVALID_OPERATION;
		free(bgra);
	}
}

void glGenFramebuffers(GLsizei n, GLuint *framebuffers)
{
	GLsizei k;
	int i;

	if (n < 0 || !framebuffers) {
		g_gl_err = GL_INVALID_VALUE;
		return;
	}
	for (k = 0; k < n; k++) {
		framebuffers[k] = 0;
		for (i = 0; i < MAX_FBOS; i++) {
			if (!g_fbos[i].used) {
				memset(&g_fbos[i], 0, sizeof g_fbos[i]);
				g_fbos[i].used = 1;
				framebuffers[k] = (GLuint)(i + 1);
				break;
			}
		}
	}
}

void glDeleteFramebuffers(GLsizei n, const GLuint *framebuffers)
{
	GLsizei k;

	if (n < 0 || !framebuffers)
		return;
	for (k = 0; k < n; k++) {
		GLuint id = framebuffers[k];

		if (id && id <= MAX_FBOS) {
			if (g_bound_fbo == id)
				g_bound_fbo = 0;
			memset(&g_fbos[id - 1], 0, sizeof g_fbos[id - 1]);
		}
	}
}

void glBindFramebuffer(GLenum target, GLuint framebuffer)
{
	if (target != GL_FRAMEBUFFER) {
		g_gl_err = GL_INVALID_ENUM;
		return;
	}
	g_bound_fbo = framebuffer;
}

void glFramebufferTexture2D(GLenum target, GLenum attachment, GLenum textarget,
			    GLuint texture, GLint level)
{
	if (target != GL_FRAMEBUFFER || attachment != GL_COLOR_ATTACHMENT0 ||
	    textarget != GL_TEXTURE_2D || level != 0 ||
	    !g_bound_fbo || g_bound_fbo > MAX_FBOS) {
		g_gl_err = GL_INVALID_OPERATION;
		return;
	}
	g_fbos[g_bound_fbo - 1].color_tex = texture;
}

GLenum glCheckFramebufferStatus(GLenum target)
{
	GLuint tex;

	if (target != GL_FRAMEBUFFER)
		return 0;
	if (!g_bound_fbo)
		return g_cur_surf ? GL_FRAMEBUFFER_COMPLETE : 0;
	if (g_bound_fbo > MAX_FBOS || !g_fbos[g_bound_fbo - 1].used)
		return 0;
	tex = g_fbos[g_bound_fbo - 1].color_tex;
	if (!tex || tex > MAX_TEXTURES || !g_textures[tex - 1].handle)
		return 0;
	return GL_FRAMEBUFFER_COMPLETE;
}

/* ---------------- Draw & ReadPixels (Hardware SGX531) ---------------- */

static int active_target(uint32_t *handle, uint32_t *w, uint32_t *h)
{
	if (g_bound_fbo) {
		GLuint tid;

		if (g_bound_fbo > MAX_FBOS || !g_fbos[g_bound_fbo - 1].used)
			return 0;
		tid = g_fbos[g_bound_fbo - 1].color_tex;
		if (!tid || tid > MAX_TEXTURES || !g_textures[tid - 1].handle)
			return 0;
		*handle = g_textures[tid - 1].handle;
		*w = g_textures[tid - 1].width;
		*h = g_textures[tid - 1].height;
		return 1;
	}
	if (!g_cur_surf || !g_cur_surf->handle)
		return 0;
	*handle = g_cur_surf->handle;
	*w = g_cur_surf->width;
	*h = g_cur_surf->height;
	return 1;
}

/* ---------------- Hardware TA -> 3D Multi-Triangle & Z-Buffer Pipeline (Faza 5/6) ---------------- */

#define GL_TA_PAGES       768U
#define GL_TA_TABLE_WORDS 16384U
#define GL_TA_POOL_SMALL  0x20000U
#define GL_TA_POOL_LARGE  0x30000U
#define GL_TA_BYTES       (GL_TA_POOL_LARGE + 4096U * GL_TA_PAGES)
#define GL_TA_DESCRIPTOR  0x10000U
#define GL_TA_STREAM      0x10100U
#define GL_TA_VERTICES    0x11000U
#define GL_TA_INDICES     0x12000U
#define GL_TA_STATE_PDS   0x13000U
#define GL_TA_VERTEX_PDS  0x14000U
#define GL_TA_FLUSH_PDS   0x15000U
#define GL_TA_END_PDS     0x16000U
#define GL_TA_USE         0x17000U
#define GL_TA_STATE_DATA  0x18000U
#define GL_TA_PIXEL_USE   0x19000U
#define GL_TA_PIXEL_PDS   0x1a000U
#define GL_TA_PIXEL_USE_EXTRA 0x19400U
#define GL_TA_MAX_VERTS   256U
#define GL_TA_MAX_INDICES 2048U
#define GL_TA_MAX_BATCHES 16U

struct gles2_ta_batch {
	uint32_t argb;
	uint32_t ispa;
	uint32_t idx_start;
	uint32_t idx_count;
};

struct gles2_ta_scene {
	int pending;
	uint32_t target_handle;
	uint32_t width;
	uint32_t height;
	uint32_t clear_argb;
	uint32_t vcount;
	uint32_t icount;
	uint32_t bcount;
	float verts_xyz[GL_TA_MAX_VERTS * 3U];
	uint16_t indices[GL_TA_MAX_INDICES];
	struct gles2_ta_batch batches[GL_TA_MAX_BATCHES];
};
static struct gles2_ta_scene g_ta_scene;

static void gles2_ta_reset_scene(void)
{
	memset(&g_ta_scene, 0, sizeof g_ta_scene);
}

static uint32_t gles2_current_ispa(void)
{
	/* SGX531 ISPA: DCMPMODE in [24:22], TAGWRITEDIS=bit21, DWRITEDIS=bit20 */
	if (!g_depth_test_enabled)
		return 0x01d00000U; /* (7 << 22) | (1 << 20): ALWAYS, no depth write */
	switch (g_depth_func) {
	case GL_NEVER:    return 0U << 22;
	case GL_LESS:     return 1U << 22;
	case GL_EQUAL:    return 2U << 22;
	case GL_LEQUAL:   return 3U << 22;
	case GL_GREATER:  return 4U << 22;
	case GL_NOTEQUAL: return 5U << 22;
	case GL_GEQUAL:   return 6U << 22;
	case GL_ALWAYS:   return 7U << 22;
	default:          return 1U << 22;
	}
}

static uint32_t gles2_ta_doutu(uint32_t offset)
{
	return 10U | ((offset << 4) & 0x7ff00U) | ((offset >> 11) & 0xf0U);
}

static int gles2_ta_ensure_bo(void)
{
	struct drm_pd10_sgx_bo_create bo;

	if (g_ta_bo.handle)
		return 1;
	memset(&bo, 0, sizeof bo);
	bo.size = GL_TA_BYTES;
	if (ioctl(g_dpy.fd, DRM_IOCTL_PD10_SGX_BO_CREATE, &bo) != 0)
		return 0;
	if ((bo.gpu_va & 4095U) || bo.gpu_va < 0x400000U ||
	    bo.gpu_va > 0x0f000000U - GL_TA_BYTES) {
		close_bo(g_dpy.fd, bo.handle);
		return 0;
	}
	g_ta_bo.handle = bo.handle;
	g_ta_bo.gpu_va = (uint32_t)bo.gpu_va;
	g_ta_bo.size = (uint32_t)bo.actual_size;
	return 1;
}

static void gles2_transform_vertex(const struct gl_program *pr, const uint8_t *src,
				   GLint attrib_size, uint32_t w, uint32_t h,
				   float *out_xyz)
{
	float v[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
	float p[4];
	float inv_w, z_ndc;
	int j;

	for (j = 0; j < attrib_size && j < 4; j++)
		memcpy(&v[j], src + (size_t)j * sizeof(float), sizeof(float));

	if (pr && pr->has_mvp) {
		const float *m = pr->uniform_mvp;

		for (j = 0; j < 4; j++) {
			p[j] = m[0 * 4 + j] * v[0] + m[1 * 4 + j] * v[1] +
			       m[2 * 4 + j] * v[2] + m[3 * 4 + j] * v[3];
		}
	} else {
		memcpy(p, v, sizeof p);
	}

	if (p[3] > -1e-5f && p[3] < 1e-5f)
		p[3] = (p[3] >= 0.0f) ? 1e-5f : -1e-5f;
	inv_w = 1.0f / p[3];
	out_xyz[0] = (p[0] * inv_w + 1.0f) * 0.5f * (float)w;
	out_xyz[1] = (p[1] * inv_w + 1.0f) * 0.5f * (float)h;
	if (out_xyz[0] < 0.0f) out_xyz[0] = 0.0f;
	if (out_xyz[0] > (float)w) out_xyz[0] = (float)w;
	if (out_xyz[1] < 0.0f) out_xyz[1] = 0.0f;
	if (out_xyz[1] > (float)h) out_xyz[1] = (float)h;
	z_ndc = p[2] * inv_w;
	if (z_ndc < -1.0f) z_ndc = -1.0f;
	if (z_ndc > 1.0f) z_ndc = 1.0f;
	out_xyz[2] = (z_ndc + 1.0f) * 0.5f;
}

static int gles2_ta_add_batch(uint32_t target_handle, uint32_t w, uint32_t h,
			      uint32_t argb, const float *verts_xyz,
			      uint32_t vcount, const uint16_t *tri_idx,
			      uint32_t icount)
{
	uint32_t vbase, ibase, i;
	struct gles2_ta_batch *b;

	if (!vcount || !icount || (icount % 3U) != 0U)
		return 0;
	if (g_ta_scene.pending &&
	    (g_ta_scene.target_handle != target_handle ||
	     g_ta_scene.width != w || g_ta_scene.height != h))
		return 0;
	if (g_ta_scene.bcount >= GL_TA_MAX_BATCHES ||
	    g_ta_scene.vcount + vcount > GL_TA_MAX_VERTS ||
	    g_ta_scene.icount + icount > GL_TA_MAX_INDICES)
		return 0;

	if (!g_ta_scene.pending) {
		g_ta_scene.pending = 1;
		g_ta_scene.target_handle = target_handle;
		g_ta_scene.width = w;
		g_ta_scene.height = h;
		g_ta_scene.clear_argb = 0xff000000U | pack_rgb24(g_clear_rgba);
	}
	vbase = g_ta_scene.vcount;
	ibase = g_ta_scene.icount;
	memcpy(g_ta_scene.verts_xyz + vbase * 3U, verts_xyz,
	       (size_t)vcount * 3U * sizeof(float));

	b = &g_ta_scene.batches[g_ta_scene.bcount];
	b->argb = argb;
	b->ispa = gles2_current_ispa();
	b->idx_start = ibase;
	b->idx_count = 0U;

	for (i = 0; i + 2U < icount; i += 3U) {
		uint16_t i0 = tri_idx[i];
		uint16_t i1 = tri_idx[i + 1U];
		uint16_t i2 = tri_idx[i + 2U];
		float x0, y0, x1, y1, x2, y2, cross;

		if (i0 >= vcount || i1 >= vcount || i2 >= vcount)
			return 0;
		x0 = verts_xyz[3U * i0];
		y0 = verts_xyz[3U * i0 + 1U];
		x1 = verts_xyz[3U * i1];
		y1 = verts_xyz[3U * i1 + 1U];
		x2 = verts_xyz[3U * i2];
		y2 = verts_xyz[3U * i2 + 1U];
		cross = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0);
		if (cross == 0.0f)
			continue;
		if (cross > 0.0f) {
			uint16_t tmp = i1;
			i1 = i2;
			i2 = tmp;
		}
		g_ta_scene.indices[ibase + b->idx_count++] = (uint16_t)(vbase + i0);
		g_ta_scene.indices[ibase + b->idx_count++] = (uint16_t)(vbase + i1);
		g_ta_scene.indices[ibase + b->idx_count++] = (uint16_t)(vbase + i2);
	}
	if (!b->idx_count)
		return 1;
	g_ta_scene.vcount += vcount;
	g_ta_scene.icount += b->idx_count;
	g_ta_scene.bcount++;
	return 1;
}

static int gles2_ta_flush_scene(void)
{
	uint32_t *mem;
	uint32_t va, req_base, pool_off, first, last, cols, rows, i, b, si;
	uint32_t *desc, *s, *vdst;
	uint16_t *idst;
	int is_large;
	struct pd10_sgx_upload up;
	struct drm_pd10_sgx_ta_submit ta;
	struct drm_pd10_sgx_render3d r3d;

	if (!g_ta_scene.pending)
		return 1;
	if (!g_ta_scene.bcount || !g_ta_scene.icount) {
		gles2_ta_reset_scene();
		return 1;
	}
	if (!gles2_ta_ensure_bo()) {
		gles2_ta_reset_scene();
		return 0;
	}

	is_large = (g_ta_scene.width > 64U || g_ta_scene.height > 64U);
	pool_off = is_large ? GL_TA_POOL_LARGE : GL_TA_POOL_SMALL;
	cols = g_ta_scene.width / 16U;
	rows = (g_ta_scene.height + 15U) / 16U;

	mem = (uint32_t *)calloc(1, pool_off);
	if (!mem) {
		gles2_ta_reset_scene();
		return 0;
	}

	va = g_ta_bo.gpu_va;
	req_base = va & 0x0ff00000U;
	first = (va + pool_off - req_base) >> 12;
	last = first + GL_TA_PAGES - 1U;
	if (!first || last >= GL_TA_TABLE_WORDS) {
		free(mem);
		gles2_ta_reset_scene();
		return 0;
	}

	/* 1. DPM freelist page table + descriptor */
	memset(mem, 0xff, GL_TA_TABLE_WORDS * sizeof(uint32_t));
	for (i = first; i <= last; i++) {
		mem[i] = ((i == first ? 0xffffU : i - 1U) << 16) |
			 (i == last ? 0xffffU : i + 1U);
	}
	desc = mem + GL_TA_DESCRIPTOR / 4U;
	memset(desc, 0, 15U * sizeof(uint32_t));
	desc[1] = GL_TA_PAGES;
	desc[2] = desc[6] = (last << 16) | first;
	desc[3] = desc[7] = (last - 1U) << 16;
	desc[4] = va;
	desc[11] = GL_TA_PAGES + 16U;
	desc[12] = GL_TA_PAGES - 477U;
	desc[13] = GL_TA_PAGES + 16U;
	desc[14] = desc[12] > 473U ? desc[12] - 473U : 0U;

	/* 2. Vertex/Flush/End USSE + PDS programs */
	{
		const uint32_t vertex_use[] = { 0xa0000000U, 0x28a13001U, 0xa0200000U, 0xfb275000U };
		const uint32_t flush_use[] = { 0U, 0xf8040140U };
		const uint32_t end_use[] = { 0xa0000000U, 0x28a11001U, 0xa0200100U, 0xfb2f4000U };
		const uint32_t state_use[] = { 0xa0000000U, 0x28a1a001U, 0xa0200580U, 0xfb2f4000U };
		const uint32_t vp[] = {
			va + GL_TA_VERTICES, 3U, 16U, 0U, gles2_ta_doutu(0U), 0U, 0U, 0U,
			0x67800072U, 0x2f032343U, 0x030403e5U, 0xaf000000U
		};
		const uint32_t fp[] = {
			gles2_ta_doutu(64U), 0U, 0U, 0U, 0x07000345U, 0xaf000000U
		};
		const uint32_t ep[] = {
			0x2000U, 0U, 0U, 0U, ((cols - 1U) << 16) | (rows - 1U), 0x100U, 0U, 0U,
			gles2_ta_doutu(128U), 0U, 0U, 0U,
			0x07030346U, 0x07070346U, 0x07080345U, 0xaf000000U
		};
		memcpy(mem + GL_TA_USE / 4U, vertex_use, sizeof vertex_use);
		memcpy(mem + (GL_TA_USE + 64U) / 4U, flush_use, sizeof flush_use);
		memcpy(mem + (GL_TA_USE + 128U) / 4U, end_use, sizeof end_use);
		memcpy(mem + (GL_TA_USE + 192U) / 4U, state_use, sizeof state_use);
		memcpy(mem + GL_TA_VERTEX_PDS / 4U, vp, sizeof vp);
		memcpy(mem + GL_TA_FLUSH_PDS / 4U, fp, sizeof fp);
		memcpy(mem + GL_TA_END_PDS / 4U, ep, sizeof ep);
	}

	/* 3. Vertices & indices */
	vdst = mem + GL_TA_VERTICES / 4U;
	for (i = 0; i < g_ta_scene.vcount; i++) {
		float xyzw[4];

		xyzw[0] = g_ta_scene.verts_xyz[3U * i];
		xyzw[1] = g_ta_scene.verts_xyz[3U * i + 1U];
		xyzw[2] = g_ta_scene.verts_xyz[3U * i + 2U];
		xyzw[3] = 1.0f;
		memcpy(vdst + 4U * i, xyzw, sizeof xyzw);
	}
	idst = (uint16_t *)(mem + GL_TA_INDICES / 4U);
	memcpy(idst, g_ta_scene.indices, (size_t)g_ta_scene.icount * sizeof(uint16_t));

	/* 4. Per-batch pixel shaders, MTE states, and VDM stream */
	s = mem + GL_TA_STREAM / 4U;
	si = 0U;
	for (b = 0; b < g_ta_scene.bcount; b++) {
		const struct gles2_ta_batch *bt = &g_ta_scene.batches[b];
		uint32_t st_off = GL_TA_STATE_DATA + b * 64U;
		uint32_t sp_off = GL_TA_STATE_PDS + b * 128U;
		uint32_t px_pds_off = GL_TA_PIXEL_PDS + b * 256U;
		uint32_t px_use_off = (b == 0U) ? GL_TA_PIXEL_USE :
				      (GL_TA_PIXEL_USE_EXTRA + (b - 1U) * 128U);
		uint32_t use_rel = px_use_off - GL_TA_PIXEL_USE;
		uint32_t px_off = (va + px_pds_off - req_base) >> 4;
		uint32_t *st = mem + st_off / 4U;
		uint32_t *sp = mem + sp_off / 4U;
		uint32_t *secondary = mem + px_pds_off / 4U;
		uint32_t *primary = secondary + 32;
		uint32_t *use = mem + px_use_off / 4U;

		secondary[0] = (use_rel + 0x40U) << 4;
		secondary[1] = 4U;
		secondary[12] = 0x07000305U;
		secondary[13] = 0xaf000000U;
		primary[0] = use_rel << 4;
		primary[1] = 4U;
		primary[16] = 0x07000305U;
		primary[17] = 0xaf000000U;

		use[0] = bt->argb & 0x1fffffU;
		use[1] = 0xfca40001U | ((bt->argb >> 26) << 12) | (((bt->argb >> 21) & 31U) << 4);
		use[17] = 0xf8040140U;

		st[0] = 0xd4c1U;
		st[1] = bt->ispa;
		st[2] = (3U << 26) | px_off;
		st[3] = 0x20030001U;
		st[4] = (4U << 26) | (px_off + 8U);
		st[5] = 0x80000000U | (cols - 1U);
		st[6] = rows - 1U;
		st[7] = 0x04001000U;
		st[8] = 0x10000U;
		st[9] = st[10] = 0U;

		sp[0] = va + st_off;
		sp[1] = 0x140000aU;
		sp[8] = gles2_ta_doutu(192U) | 0x200000U;
		sp[12] = 0x87000000U;
		sp[13] = 0x90000006U;
		sp[14] = 0x07000203U;
		sp[15] = 0x87040000U;
		sp[16] = 0x90000006U;
		sp[17] = 0x07040203U;
		sp[18] = 0x07080305U;
		sp[19] = 0xaf000000U;

		s[si++] = 0x40000000U | ((va + sp_off - req_base) >> 4);
		s[si++] = 0x02022200U | (3U << 26) | 3U;
		s[si++] = 0x81c00000U | bt->idx_count;
		s[si++] = va + GL_TA_INDICES + bt->idx_start * (uint32_t)sizeof(uint16_t);
		s[si++] = 0x70000000U;
		s[si++] = 0x003fffffU;
		s[si++] = 0x70000000U | ((va + GL_TA_VERTEX_PDS - req_base) >> 4);
		s[si++] = 0x03800100U | 2U;
	}
	s[si++] = 0x40000000U | ((va + GL_TA_FLUSH_PDS - req_base) >> 4);
	s[si++] = 0xe100U | (1U << 26);
	s[si++] = 0x60000000U | ((va + GL_TA_END_PDS - req_base) >> 4);
	s[si++] = 0x02022201U | (3U << 26);
	s[si++] = 0xc0000000U;

	/* 5. Upload TA control+geometry+clean region/TPC area */
	memset(&up, 0, sizeof up);
	up.version = PD10_SGX_ABI;
	up.handle = g_ta_bo.handle;
	up.offset = 0U;
	up.size = pool_off;
	up.user_ptr = (uint64_t)(uintptr_t)mem;
	if (ioctl(g_dpy.fd, DRM_IOCTL_PD10_SGX_BO_WRITE, &up) != 0) {
		free(mem);
		gles2_ta_reset_scene();
		return 0;
	}
	free(mem);

	/* 6. Kick hardware TA (tiler) */
	memset(&ta, 0, sizeof ta);
	ta.ta_handle = g_ta_bo.handle;
	ta.request_base = req_base;
	ta.pds_va = req_base;
	ta.use0_va = va + GL_TA_PIXEL_USE;
	ta.use10_va = va + GL_TA_USE;
	ta.reserved[0] = is_large ? ((g_ta_scene.width << 16) | g_ta_scene.height) : 0U;
	if (ioctl(g_dpy.fd, DRM_IOCTL_PD10_SGX_TA_SUBMIT, &ta) != 0 ||
	    ta.bif_fault != 0U || ta.irq_hits == 0U) {
		fprintf(stderr, "GLES2_TA_SUBMIT_FAIL errno=%d irq=%u bif=%08x/%08x w=%u h=%u\n",
			errno, ta.irq_hits, ta.bif_int_stat, ta.bif_fault,
			g_ta_scene.width, g_ta_scene.height);
		gles2_ta_reset_scene();
		return 0;
	}

	/* 7. Kick hardware 3D directly from TA TE regions into target_handle */
	memset(&r3d, 0, sizeof r3d);
	r3d.out_handle = g_ta_scene.target_handle;
	r3d.scene = PD10_SGX_RENDER3D_RED;
	r3d.reserved[0] = g_ta_bo.handle;
	r3d.reserved[1] = is_large ? ((g_ta_scene.width << 16) | g_ta_scene.height) : 0U;
	r3d.event_status = g_ta_scene.clear_argb;
	gles2_ta_reset_scene();
	if (ioctl(g_dpy.fd, DRM_IOCTL_PD10_SGX_RENDER3D, &r3d) != 0 ||
	    r3d.bif_fault != 0U || r3d.irq_hits == 0U) {
		fprintf(stderr, "GLES2_RENDER3D_FAIL errno=%d irq=%u bif=%08x/%08x w=%u h=%u\n",
			errno, r3d.irq_hits, r3d.bif_int_stat, r3d.bif_fault,
			g_ta_scene.width, g_ta_scene.height);
		return 0;
	}

	return 1;
}

static uint32_t gles2_expand_mode(GLenum mode, const uint16_t *src_idx,
				  uint32_t src_count, uint16_t *dst_idx,
				  uint32_t dst_cap)
{
	uint32_t out = 0, i;

	if (mode == GL_TRIANGLES) {
		uint32_t n = (src_count / 3U) * 3U;
		if (n > dst_cap)
			return 0;
		for (i = 0; i < n; i++)
			dst_idx[out++] = src_idx[i];
		return out;
	}
	if (mode == GL_TRIANGLE_STRIP) {
		if (src_count < 3U)
			return 0;
		for (i = 0; i + 2U < src_count && out + 3U <= dst_cap; i++) {
			if (i & 1U) {
				dst_idx[out++] = src_idx[i + 1U];
				dst_idx[out++] = src_idx[i];
				dst_idx[out++] = src_idx[i + 2U];
			} else {
				dst_idx[out++] = src_idx[i];
				dst_idx[out++] = src_idx[i + 1U];
				dst_idx[out++] = src_idx[i + 2U];
			}
		}
		return out;
	}
	if (mode == GL_TRIANGLE_FAN) {
		if (src_count < 3U)
			return 0;
		for (i = 1U; i + 1U < src_count && out + 3U <= dst_cap; i++) {
			dst_idx[out++] = src_idx[0];
			dst_idx[out++] = src_idx[i];
			dst_idx[out++] = src_idx[i + 1U];
		}
		return out;
	}
	return 0;
}

void glDrawArrays(GLenum mode, GLint first, GLsizei count)
{
	uint32_t target_handle, w, h;
	const uint8_t *base;
	size_t step;
	struct pd10_sgx_frame fr;
	int i, cross;

	if ((mode != GL_TRIANGLES && mode != GL_TRIANGLE_STRIP && mode != GL_TRIANGLE_FAN) ||
	    first < 0 || count < 3) {
		g_gl_err = GL_INVALID_VALUE;
		return;
	}
	if (!g_dpy.initialized || !g_cur_ctx || !g_cur_program || !g_attrib_enabled ||
	    !active_target(&target_handle, &w, &h)) {
		g_gl_err = GL_INVALID_OPERATION;
		return;
	}
	step = g_attrib_stride ? (size_t)g_attrib_stride : (size_t)g_attrib_size * sizeof(GLfloat);
	if (g_attrib_vbo) {
		uintptr_t off = (uintptr_t)g_attrib_ptr;
		struct gl_buffer *b = &g_buffers[g_attrib_vbo - 1];

		if (!b->data || off + (size_t)(first + count) * step > b->size) {
			g_gl_err = GL_INVALID_OPERATION;
			return;
		}
		base = b->data + off;
	} else {
		if (!g_attrib_ptr) {
			g_gl_err = GL_INVALID_OPERATION;
			return;
		}
		base = (const uint8_t *)g_attrib_ptr;
	}

	/* Multi-triangle mesh, strip/fan, Z-buffer, or >64x64 -> hardware TA -> 3D pipeline */
	if (count > 3 || mode != GL_TRIANGLES || g_depth_test_enabled || w > 64U || h > 64U) {
		float verts_xyz[GL_TA_MAX_VERTS * 3U];
		uint16_t raw_idx[GL_TA_MAX_VERTS];
		uint16_t tri_idx[GL_TA_MAX_INDICES];
		uint32_t icount, k, argb;
		const struct gl_program *pr = &g_programs[g_cur_program - 1];

		if ((uint32_t)count > GL_TA_MAX_VERTS) {
			g_gl_err = GL_INVALID_VALUE;
			return;
		}
		for (k = 0; k < (uint32_t)count; k++) {
			gles2_transform_vertex(pr, base + (size_t)(first + (GLint)k) * step,
					       g_attrib_size, w, h, &verts_xyz[3U * k]);
			raw_idx[k] = (uint16_t)k;
		}
		icount = gles2_expand_mode(mode, raw_idx, (uint32_t)count,
					   tri_idx, GL_TA_MAX_INDICES);
		argb = 0xff000000U | pack_rgb24(pr->uniform_rgba);
		if (!icount || !gles2_ta_add_batch(target_handle, w, h, argb, verts_xyz,
						   (uint32_t)count, tri_idx, icount) ||
		    (!g_depth_test_enabled && !gles2_ta_flush_scene()))
			g_gl_err = GL_INVALID_OPERATION;
		return;
	}

	if (mode != GL_TRIANGLES) {
		g_gl_err = GL_INVALID_OPERATION;
		return;
	}

	memset(&fr, 0, sizeof fr);
	fr.version = PD10_SGX_ABI;
	fr.width = w;
	fr.height = h;
	fr.background = pack_rgb24(g_clear_rgba);
	fr.alpha = clamp_u8_f(g_programs[g_cur_program - 1].uniform_rgba[3]);
	if (g_blend_enabled)
		fr.flags |= PD10_FRAME_BLEND;
	if (g_bound_tex && g_bound_tex <= MAX_TEXTURES &&
	    g_textures[g_bound_tex - 1].handle &&
	    g_textures[g_bound_tex - 1].handle != target_handle &&
	    g_textures[g_bound_tex - 1].width == w &&
	    g_textures[g_bound_tex - 1].height == h) {
		fr.flags |= PD10_FRAME_TEXTURE;
		fr.texture_handle = g_textures[g_bound_tex - 1].handle;
	}
	fr.triangle.handle = target_handle;
	fr.triangle.rgb = pack_rgb24(g_programs[g_cur_program - 1].uniform_rgba);

	for (i = 0; i < 3; i++) {
		float xy[2];

		memcpy(xy, base + (size_t)(first + i) * step, sizeof xy);
		fr.triangle.xy[2 * i] = ndc_to_px(xy[0], w);
		fr.triangle.xy[2 * i + 1] = ndc_to_px(xy[1], h);
	}
	/* Ensure negative 2D cross product required by pd10_frame() winding check. */
	cross = ((int)fr.triangle.xy[2] - (int)fr.triangle.xy[0]) *
		((int)fr.triangle.xy[5] - (int)fr.triangle.xy[1]) -
		((int)fr.triangle.xy[4] - (int)fr.triangle.xy[0]) *
		((int)fr.triangle.xy[3] - (int)fr.triangle.xy[1]);
	if (cross >= 0) {
		uint32_t tx = fr.triangle.xy[2], ty = fr.triangle.xy[3];

		fr.triangle.xy[2] = fr.triangle.xy[4];
		fr.triangle.xy[3] = fr.triangle.xy[5];
		fr.triangle.xy[4] = tx;
		fr.triangle.xy[5] = ty;
	}

	if (ioctl(g_dpy.fd, DRM_IOCTL_PD10_SGX_FRAME, &fr) != 0 ||
	    fr.bif_fault != 0U || fr.irq == 0U)
		g_gl_err = GL_INVALID_OPERATION;
}

void glDrawElements(GLenum mode, GLsizei count, GLenum type, const void *indices)
{
	uint32_t target_handle, w, h;
	const uint8_t *vbase, *ibase;
	size_t step, isz;
	uint16_t raw_idx[GL_TA_MAX_INDICES];
	uint16_t tri_idx[GL_TA_MAX_INDICES];
	float verts_xyz[GL_TA_MAX_VERTS * 3U];
	uint32_t max_v = 0, icount, k, argb;
	const struct gl_program *pr;

	if ((mode != GL_TRIANGLES && mode != GL_TRIANGLE_STRIP && mode != GL_TRIANGLE_FAN) ||
	    count < 3 || (uint32_t)count > GL_TA_MAX_INDICES ||
	    (type != GL_UNSIGNED_SHORT && type != GL_UNSIGNED_INT)) {
		g_gl_err = GL_INVALID_VALUE;
		return;
	}
	if (!g_dpy.initialized || !g_cur_ctx || !g_cur_program || !g_attrib_enabled ||
	    !active_target(&target_handle, &w, &h)) {
		g_gl_err = GL_INVALID_OPERATION;
		return;
	}
	isz = (type == GL_UNSIGNED_SHORT) ? sizeof(uint16_t) : sizeof(uint32_t);
	if (g_bound_ibo) {
		uintptr_t ioff = (uintptr_t)indices;
		struct gl_buffer *ib = &g_buffers[g_bound_ibo - 1];

		if (!ib->data || ioff + (size_t)count * isz > ib->size) {
			g_gl_err = GL_INVALID_OPERATION;
			return;
		}
		ibase = ib->data + ioff;
	} else {
		if (!indices) {
			g_gl_err = GL_INVALID_OPERATION;
			return;
		}
		ibase = (const uint8_t *)indices;
	}
	for (k = 0; k < (uint32_t)count; k++) {
		uint32_t idx_val;

		if (type == GL_UNSIGNED_SHORT) {
			uint16_t u16;
			memcpy(&u16, ibase + k * sizeof(uint16_t), sizeof u16);
			idx_val = u16;
		} else {
			memcpy(&idx_val, ibase + k * sizeof(uint32_t), sizeof idx_val);
		}
		if (idx_val >= GL_TA_MAX_VERTS) {
			g_gl_err = GL_INVALID_VALUE;
			return;
		}
		raw_idx[k] = (uint16_t)idx_val;
		if (idx_val + 1U > max_v)
			max_v = idx_val + 1U;
	}
	step = g_attrib_stride ? (size_t)g_attrib_stride : (size_t)g_attrib_size * sizeof(GLfloat);
	if (g_attrib_vbo) {
		uintptr_t voff = (uintptr_t)g_attrib_ptr;
		struct gl_buffer *vb = &g_buffers[g_attrib_vbo - 1];

		if (!vb->data || voff + (size_t)max_v * step > vb->size) {
			g_gl_err = GL_INVALID_OPERATION;
			return;
		}
		vbase = vb->data + voff;
	} else {
		if (!g_attrib_ptr) {
			g_gl_err = GL_INVALID_OPERATION;
			return;
		}
		vbase = (const uint8_t *)g_attrib_ptr;
	}
	pr = &g_programs[g_cur_program - 1];
	for (k = 0; k < max_v; k++) {
		gles2_transform_vertex(pr, vbase + (size_t)k * step,
				       g_attrib_size, w, h, &verts_xyz[3U * k]);
	}
	icount = gles2_expand_mode(mode, raw_idx, (uint32_t)count,
				   tri_idx, GL_TA_MAX_INDICES);
	argb = 0xff000000U | pack_rgb24(pr->uniform_rgba);
	if (!icount || !gles2_ta_add_batch(target_handle, w, h, argb, verts_xyz,
					   max_v, tri_idx, icount) ||
	    (!g_depth_test_enabled && !gles2_ta_flush_scene()))
		g_gl_err = GL_INVALID_OPERATION;
}

void glReadPixels(GLint x, GLint y, GLsizei width, GLsizei height,
		  GLenum format, GLenum type, void *pixels)
{
	uint32_t target_handle, tw, th;
	uint32_t *bgra;
	struct drm_pd10_sgx_bo_read rd;
	uint8_t *dst = (uint8_t *)pixels;
	GLsizei row, col;

	if (format != GL_RGBA || type != GL_UNSIGNED_BYTE || !pixels ||
	    x < 0 || y < 0 || width <= 0 || height <= 0) {
		g_gl_err = GL_INVALID_VALUE;
		return;
	}
	if (!g_dpy.initialized || !active_target(&target_handle, &tw, &th) ||
	    (uint32_t)(x + width) > tw || (uint32_t)(y + height) > th) {
		g_gl_err = GL_INVALID_OPERATION;
		return;
	}
	if (!gles2_ta_flush_scene()) {
		g_gl_err = GL_INVALID_OPERATION;
		return;
	}
	bgra = (uint32_t *)malloc((size_t)tw * (size_t)th * sizeof(uint32_t));
	if (!bgra) {
		g_gl_err = GL_OUT_OF_MEMORY;
		return;
	}
	memset(&rd, 0, sizeof rd);
	rd.handle = target_handle;
	rd.offset = 0U;
	rd.size = tw * th * 4U;
	rd.user_ptr = (uint64_t)(uintptr_t)bgra;
	if (ioctl(g_dpy.fd, DRM_IOCTL_PD10_SGX_BO_READ, &rd) != 0) {
		free(bgra);
		g_gl_err = GL_INVALID_OPERATION;
		return;
	}
	for (row = 0; row < height; row++) {
		for (col = 0; col < width; col++) {
			uint32_t p = bgra[(size_t)(y + row) * tw + (size_t)(x + col)];
			uint8_t *out = dst + ((size_t)row * (size_t)width + (size_t)col) * 4U;

			out[0] = (uint8_t)((p >> 16) & 0xffU); /* R */
			out[1] = (uint8_t)((p >> 8) & 0xffU);  /* G */
			out[2] = (uint8_t)(p & 0xffU);         /* B */
			out[3] = (uint8_t)((p >> 24) & 0xffU); /* A */
		}
	}
	free(bgra);
}
