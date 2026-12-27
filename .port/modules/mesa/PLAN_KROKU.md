# PLAN KROKU: mesa (Stage 4B.3 — przekazanie rt_handle w pd10_kick)

## Obserwacja (`boot-f4ce58a5/mesa-probe.txt`, `b304-d0695dd`)
- `MESA_SMOKE=PASS PLATFORM=gbm EGL=1.5 VENDOR="Mesa" RENDERER="PowerVR SGX545 (ISP counters)" VERSION="OpenGL ES 3.0 Mesa 26.2.5"`.
- `pd10_kick` wywołuje `DRM_IOCTL_PD10_SGX_SUBMIT_JOB` dla `32x32` i `64x64`, ale dostaje `rc=-22` (`-EINVAL`), bo `req.rt_handle == 0` (wymagany przy `PD10_JOB_FLAG_3D`).

## Plan 1 małego kroku
1. W `current/payload/mesa/sgx_pd10_backend.c` w `pd10_kick`: znaleźć `rt_bo` dla render targetu (`c->target`) i przekazać `req.rt_handle = rt_bo->handle` do `DRM_IOCTL_PD10_SGX_SUBMIT_JOB`.
