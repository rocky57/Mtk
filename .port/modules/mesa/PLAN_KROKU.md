# PLAN KROKU: mesa (Stage 4B.3 — diagnoza rt_handle w pd10_kick)

## Obserwacja (`boot-94827225/mesa-probe.txt`, `b305-812358e`)
- `MESA_SMOKE=PASS PLATFORM=gbm EGL=1.5 VENDOR="Mesa" RENDERER="PowerVR SGX545 (ISP counters)" VERSION="OpenGL ES 3.0 Mesa 26.2.5" CLEAR_RGB=000000`.
- `frame 0` (`32x32`) odpada w `pd10_sgx_submit_job` na `width < 64U` (`-EINVAL`).
- `frame 1` (`64x64`) nadal dostaje `rc=-22` (`-EINVAL`).

## Plan 1 małego kroku
1. W `current/payload/mesa/sgx_pd10_backend.c` w `pd10_kick()` dodać `rt=%u` (`req.rt_handle`) do logu `fprintf(stderr, "[sgx_pd10] kick ...")`, żeby potwierdzić, czy `c->target.bo` daje niezerowy `rt_handle`.
