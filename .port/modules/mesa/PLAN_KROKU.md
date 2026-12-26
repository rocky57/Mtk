# Plan 1 kroku: mesa (Etap 4A/4B — `pd10-mesa-smoke.c` config na GBM)
- Hipoteza: W `boot-ea29cb49/mesa-probe.txt` (`b274-81e05a9`) `MESA_LOADER_DRIVER_OVERRIDE=kms_swrast` usunął błąd loadera DRI (`EGL=1.4`, `SGX_WINSYS_PD10=PASS`), ale `pd10-mesa-smoke.c` zwraca `MESA_SMOKE=FAIL REASON=context-or-surface PLATFORM=gbm`, ponieważ żąda `EGL_SURFACE_TYPE, EGL_PBUFFER_BIT` w `eglChooseConfig` na `PLATFORM=gbm` (a Mesa `egl_dri2` dla GBM wystawia `EGL_WINDOW_BIT`, nie `EGL_PBUFFER_BIT`).
- Zakres: `current/payload/mesa/pd10-mesa-smoke.c` (plus ewentualnie `ota-github.h` jeśli trzeba; `pd10-mesa-smoke` jest w `OTA_ITEMS` więc aktualizuje się też przez SMB/GitHub OTA!).
- Zmiana:
  1. W `pd10-mesa-smoke.c` spróbować `EGL_WINDOW_BIT` z `gbm_surface_create` + `eglCreateWindowSurface` na GBM, a jeśli `eglChooseConfig` z `EGL_PBUFFER_BIT` zwróci 0 na GBM — pominąć `EGL_PBUFFER_BIT` (użyć `EGL_WINDOW_BIT` / surfaceless) lub zalogować `ncfg`, `eglGetError()`, `EGL_VENDOR`/`EGL_VERSION`, żeby jednoznacznie przejść do `MESA_SMOKE=PASS`.
- Weryfikacja (host): `python3 current/payload/mesa/test-mesa-build-policy.py`, `python3 current/payload/mesa/test-sgx-winsys.py`.
- Weryfikacja (PD10): `mesa-probe.txt` -> `MESA_SMOKE=PASS` z `VENDOR`, `RENDERER`, `VERSION`, `CLEAR_RGB=00ff40`.
