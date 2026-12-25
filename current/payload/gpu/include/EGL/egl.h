/* SPDX-License-Identifier: MIT */
/* Minimal Khronos-compatible EGL 1.4 header for PD10 SGX531 Open Stack (Faza 4). */
#ifndef PD10_EGL_H
#define PD10_EGL_H

#include <stdint.h>

typedef int32_t EGLint;
typedef unsigned int EGLBoolean;
typedef unsigned int EGLenum;
typedef void *EGLConfig;
typedef void *EGLContext;
typedef void *EGLDisplay;
typedef void *EGLSurface;
typedef void *EGLNativeDisplayType;

#define EGL_FALSE                0
#define EGL_TRUE                 1
#define EGL_DEFAULT_DISPLAY      ((EGLNativeDisplayType)0)
#define EGL_NO_CONTEXT           ((EGLContext)0)
#define EGL_NO_DISPLAY           ((EGLDisplay)0)
#define EGL_NO_SURFACE           ((EGLSurface)0)

#define EGL_SUCCESS              0x3000
#define EGL_NOT_INITIALIZED      0x3001
#define EGL_BAD_ACCESS           0x3002
#define EGL_BAD_ALLOC            0x3003
#define EGL_BAD_ATTRIBUTE        0x3004
#define EGL_BAD_CONFIG           0x3005
#define EGL_BAD_CONTEXT          0x3006
#define EGL_BAD_CURRENT_SURFACE  0x3007
#define EGL_BAD_DISPLAY          0x3008
#define EGL_BAD_MATCH            0x3009
#define EGL_BAD_PARAMETER        0x300C
#define EGL_BAD_SURFACE          0x300D

#define EGL_ALPHA_SIZE           0x3021
#define EGL_BLUE_SIZE            0x3022
#define EGL_GREEN_SIZE           0x3023
#define EGL_RED_SIZE             0x3024
#define EGL_SURFACE_TYPE         0x3033
#define EGL_NONE                 0x3038
#define EGL_RENDERABLE_TYPE      0x3040
#define EGL_HEIGHT               0x3056
#define EGL_WIDTH                0x3057
#define EGL_CONTEXT_CLIENT_VERSION 0x3098

#define EGL_PBUFFER_BIT          0x0001
#define EGL_OPENGL_ES2_BIT       0x0004
#define EGL_OPENGL_ES_API        0x30A0

EGLint eglGetError(void);
EGLDisplay eglGetDisplay(EGLNativeDisplayType display_id);
EGLBoolean eglInitialize(EGLDisplay dpy, EGLint *major, EGLint *minor);
EGLBoolean eglTerminate(EGLDisplay dpy);
EGLBoolean eglBindAPI(EGLenum api);
EGLBoolean eglChooseConfig(EGLDisplay dpy, const EGLint *attrib_list,
			   EGLConfig *configs, EGLint config_size,
			   EGLint *num_config);
EGLSurface eglCreatePbufferSurface(EGLDisplay dpy, EGLConfig config,
				   const EGLint *attrib_list);
EGLBoolean eglDestroySurface(EGLDisplay dpy, EGLSurface surface);
EGLContext eglCreateContext(EGLDisplay dpy, EGLConfig config,
			    EGLContext share_context,
			    const EGLint *attrib_list);
EGLBoolean eglDestroyContext(EGLDisplay dpy, EGLContext ctx);
EGLBoolean eglMakeCurrent(EGLDisplay dpy, EGLSurface draw, EGLSurface read,
			  EGLContext ctx);

#endif
