# Plan 1 kroku: mesa (alias pd10-sgx_dri.so + eksport symboli libpd10_sgx_winsys.so)
- Hipoteza: W `boot-5645b63c/mesa-probe.txt` (`b270-a24cc07`) biblioteki `libgbm.so.1`, `libEGL.so.1` i `libGLESv2.so.2` załadowały się poprawnie (`MESA_LIBS gbm=1 egl=1 gles2=1 drm_fd=3`, `EGL=1.4`), ale:
  1. Mesa szuka sterownika DRI o nazwie jądrowej `pd10-sgx_dri.so` (z myślnikiem), a `init` tworzył alias `pd10_sgx_dri.so` (z podkreśleniem).
  2. `SGX_WINSYS_PD10=SKIP`: `pd10-mesa-smoke.c` wywołuje `dlsym` dla `pd10_sgx_winsys_open` / `pd10_sgx_bo_create` itd., które muszą być widoczne w `libpd10_sgx_winsys.so`.
- Zakres: `current/payload/init`, `current/payload/mesa/pd10-mesa-smoke.c` / `sgx_winsys_pd10.h`.
- Zmiana:
  1. W `current/payload/init` dodać alias `pd10-sgx_dri.so` w `/run/pd10/mesa-dri/`.
  2. Zweryfikować eksport symboli w `libpd10_sgx_winsys.so` / `pd10-mesa-smoke.c` tak, by `SGX_WINSYS_PD10=PASS` oraz `MESA_SMOKE=PASS` przeszły na `renderD128`.
- Weryfikacja (host): `sh -n current/payload/init`, `test-mesa-build-policy.py`, `test-sgx-winsys.py`.
- Weryfikacja (PD10): `mesa-probe.txt` -> `SGX_WINSYS_PD10=PASS` oraz `MESA_SMOKE=PASS`.
