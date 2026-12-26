# PLAN KROKU: mesa (Stage 4B.3 — diagnoza DRI2: failed to create screen)

## Obserwacja (`boot-e1bcbcfc/mesa-probe.txt`, `b292-ca52eb8`)
- `SGX_WINSYS_PD10=PASS CORE=0x01160000 REV=0x00010100 VA_BITS=28 BO_VA=0x00b23000 MMAP=1`
- `MESA_LIBS gbm=1 egl=1 gles2=1 drm_fd=3`
- `MESA-EGL: warning: egl: failed to create dri2 screen`
- `MESA-EGL: warning: DRI2: failed to create screen`
- `MESA_SMOKE=FAIL REASON=eglInitialize drm_fd=3`

## Hipoteza
`libEGL` ładuje `dri_gbm.so`, ale `dri2_create_screen` nie rozpoznaje nazwy sterownika DRM (`pd10-sgx` / `pd10_sgx`) albo `sgx_screen_create()` / `sgxws_powervr_sgx_dev_create()` zwraca błąd. Bez `LIBGL_DEBUG=verbose` i `EGL_LOG_LEVEL=debug` Mesa nie wypisuje nazwy ładowanego sterownika ani kodu błędu.

## Plan 1 małego kroku
1. W `current/payload/init` przy uruchomieniu `pd10-mesa-smoke` ustawić `LIBGL_DEBUG=verbose` oraz `EGL_LOG_LEVEL=debug` (zapisze szczegóły do `mesa-probe.txt`).
2. W `current/payload/mesa/sgx_pd10_backend.c` dodać prosty log `fprintf(stderr, "[sgx_pd10] ...")` na wejściu i wyjściu `sgxws_powervr_sgx_dev_create` / `sgxws_open_powervr_sgx` (z `rc`, `core_id`, `core_rev`), żeby w tym samym boocie potwierdzić, czy `sgx_dri.so` w ogóle wywołuje backend PD10.
