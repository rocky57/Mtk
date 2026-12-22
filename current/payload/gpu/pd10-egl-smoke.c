/* SPDX-License-Identifier: MIT */
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <stdio.h>
#include <string.h>

enum { SIDE = 64, FRAMES = 32 };

static GLuint shader(GLenum type, const char *source)
{
	GLuint name = glCreateShader(type);
	GLint ok = GL_FALSE;
	char log[512] = {0};

	glShaderSource(name, 1, &source, NULL);
	glCompileShader(name);
	glGetShaderiv(name, GL_COMPILE_STATUS, &ok);
	if (ok)
		return name;
	glGetShaderInfoLog(name, sizeof(log), NULL, log);
	fprintf(stderr, "GL shader: %s\n", log);
	glDeleteShader(name);
	return 0;
}

static int frames(GLint position, GLint colour)
{
	GLubyte pixels[SIDE][SIDE][4];

	glViewport(0, 0, SIDE, SIDE);
	glDisable(GL_DITHER);
	glClearColor(0, 0, 1, 1);
	glEnableVertexAttribArray((GLuint)position);
	for (int frame = 0; frame < FRAMES; frame++) {
		const int green = frame % 2, left = green ? 16 : 8;
		const int bottom = 8, extent = 40;
		const float x = 2.0f * left / SIDE - 1.0f;
		const float y = 2.0f * bottom / SIDE - 1.0f;
		const float span = 2.0f * extent / SIDE;
		const GLfloat vertices[] = { x, y, x + span, y, x, y + span };
		unsigned bad = 0, checked = 0;
		GLenum error;

		glClear(GL_COLOR_BUFFER_BIT);
		glUniform4f(colour, !green, green, 0, 1);
		glVertexAttribPointer((GLuint)position, 2, GL_FLOAT, GL_FALSE, 0, vertices);
		glDrawArrays(GL_TRIANGLES, 0, 3);
		memset(pixels, 0, sizeof(pixels));
		glReadPixels(0, 0, SIDE, SIDE, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
		error = glGetError();
		for (int py = 0; py < SIDE; py++) {
			for (int px = 0; px < SIDE; px++) {
				const int local_x = px - left, local_y = py - bottom;
				const GLubyte blue[] = {0, 0, 255, 255};
				const GLubyte solid[] = {green ? 0 : 255, green ? 255 : 0, 0, 255};
				const int inside = local_x >= 0 && local_y >= 0;

				/* Pixel centres on the diagonal follow the GPU edge rule. */
				if (inside && local_x + local_y == extent - 1)
					continue;
				bad += memcmp(pixels[py][px],
					      inside && local_x + local_y < extent - 1 ? solid : blue,
					      4) != 0;
				checked++;
			}
		}
		printf("EGL_FRAME=%d CHECKED=%u BAD_PIXELS=%u GL_ERROR=0x%x\n",
		       frame, checked, bad, (unsigned)error);
		if (bad || error != GL_NO_ERROR)
			return 1;
	}
	return 0;
}

int main(void)
{
	const EGLint config_attrs[] = {
		EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
		EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
		EGL_NONE,
	};
	const EGLint surface_attrs[] = {EGL_WIDTH, SIDE, EGL_HEIGHT, SIDE, EGL_NONE};
	const EGLint context_attrs[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
	EGLDisplay display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
	EGLSurface surface = EGL_NO_SURFACE;
	EGLContext context = EGL_NO_CONTEXT;
	EGLConfig config;
	EGLint count;
	GLuint vs, fs, program;
	GLint linked, position, colour;
	const char *renderer;
	int failed = 1;

	if (display == EGL_NO_DISPLAY || !eglInitialize(display, NULL, NULL) ||
	    !eglBindAPI(EGL_OPENGL_ES_API) ||
	    !eglChooseConfig(display, config_attrs, &config, 1, &count) || !count)
		goto out;
	surface = eglCreatePbufferSurface(display, config, surface_attrs);
	context = eglCreateContext(display, config, EGL_NO_CONTEXT, context_attrs);
	if (surface == EGL_NO_SURFACE || context == EGL_NO_CONTEXT ||
	    !eglMakeCurrent(display, surface, surface, context))
		goto out;

	renderer = (const char *)glGetString(GL_RENDERER);
	printf("GL_RENDERER=%s\n", renderer ? renderer : "(missing)");
	if (!renderer || !strstr(renderer, "SGX531")) {
		puts("EGL_FAIL_REASON=SGX531_RENDERER_REQUIRED");
		goto out;
	}

	vs = shader(GL_VERTEX_SHADER,
		    "attribute vec2 pos; void main(){ gl_Position=vec4(pos,0.0,1.0); }");
	fs = shader(GL_FRAGMENT_SHADER,
		    "precision mediump float; uniform vec4 rgba; void main(){ gl_FragColor=rgba; }");
	if (!vs || !fs)
		goto out;
	program = glCreateProgram();
	glAttachShader(program, vs);
	glAttachShader(program, fs);
	glLinkProgram(program);
	glGetProgramiv(program, GL_LINK_STATUS, &linked);
	if (!linked)
		goto out;
	glUseProgram(program);
	position = glGetAttribLocation(program, "pos");
	colour = glGetUniformLocation(program, "rgba");
	if (position < 0 || colour < 0)
		goto out;
	failed = frames(position, colour);
out:
	if (failed)
		fprintf(stderr, "EGL_ERROR=0x%x\n", (unsigned)eglGetError());
	if (display != EGL_NO_DISPLAY) {
		eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
		if (surface != EGL_NO_SURFACE)
			eglDestroySurface(display, surface);
		if (context != EGL_NO_CONTEXT)
			eglDestroyContext(display, context);
		eglTerminate(display);
	}
	printf("EGL_PIXEL_TEST=%s\n", failed ? "FAIL" : "PASS");
	return failed;
}
