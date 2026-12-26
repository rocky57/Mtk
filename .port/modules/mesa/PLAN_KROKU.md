# Plan 1 kroku: mesa (Etap 4B.3 — adapter `sgx_pd10.c` dla `sgxws.h` → `pd10-sgx-uapi.h`)
- Stan po `boot-0d3d8a09/mesa-probe.txt` (`b286-e2ab59b`):
  - `dri_gbm.so` załadowało się poprawnie (zniknął błąd `failed to open dri`).
  - `MESA-EGL: warning: DRI2: failed to create screen` -> `MESA_SMOKE=FAIL REASON=eglInitialize drm_fd=3`, ponieważ `sgx_powervr_sgx.c` w `sgx_dri.so` wywołuje ioctle z `powervr_sgx_drm.h`, których nie ma w naszym `pd10-sgx-probe.ko` (`pd10-sgx-uapi.h`).
- Zakres: `current/payload/mesa/build-mesa.sh`, nowy adapter `current/payload/mesa/sgx_pd10_winsys.c` (implementujący backend `sgxws.h` na bazie `pd10-sgx-uapi.h`).
- Zmiana:
  1. Sprawdzić interfejs `sgxws.h` i `sgx_powervr_sgx.c` z `The1TrueJoe/powervr_sgx`.
  2. Zaimplementować minimalny backend `sgx_pd10` (`sgxws_open`, `bo_alloc`, `bo_map`, `ctx_create`, `submit`) używający `DRM_IOCTL_PD10_SGX_*` zamiast `powervr_sgx_drm.h` i podmienić go w `build-mesa.sh`.
- Weryfikacja (host): `bash -n current/payload/mesa/build-mesa.sh`, `python3 current/payload/mesa/test-mesa-build-policy.py`.
- Weryfikacja (PD10): `mesa-probe.txt` -> `DRI2` tworzy ekran `PowerVR SGX 531` (`MESA_SMOKE=PASS`).
