# Plan kroku: mesa (naprawa sgxws_bo_valid bo->impl + diagnostyka RGB565 + pd10-mesa-smoke)

- Hipoteza (`boot-286542ef`, `b427-7b34a23`):
  1. Brak `bo->impl = kb` w `sgx_pd10_backend.c` powoduje, że `sgxws_bo_valid(&res->bo)` w całym sterowniku Gallium `sgx` zawsze zwraca `false` — blokuje `sgx_resource_get_handle()` (PRIME DMA-BUF export `fd=-1, errno=0`), VBO retire i scanout `RGB565`.
  2. `pd10-mesa-smoke.c` bez `EGL_NATIVE_VISUAL_ID=XRGB8888` wybrał nowy konfig `RGB565` dla powierzchni `XRGB8888`, przez co `eglCreateWindowSurface` zwróciło `NULL` i `CLEAR_RGB=000000`.
- Zakres: `current/payload/mesa/sgx_pd10_backend.c`, `current/payload/mesa/pd10-mesa-smoke.c`, `current/payload/home/mesa-gl.h`, `current/payload/Dockerfile.mesa`, `current/wrapper.sh.in`.
- Zmiana: patrz zsynchronizowany krok w `.port/modules/drm_kms/PLAN_KROKU.md` (1 krok: `bo->impl = kb`, log `eglGetError()` na gałęzi `RGB565` w `mesa-gl.h`, `EGL_NATIVE_VISUAL_ID` w `pd10-mesa-smoke.c`, `mesa-revision` 8 -> 9).
- Weryfikacja: host `test-mesa-build-policy.py`, `test-gpu-dl.py`; PD10: `CLEAR_RGB=00ff40`, `scanout565=1` (lub jawny `eglGetError`), `export fd>=0`, `DIRECT_KMS=1`.
