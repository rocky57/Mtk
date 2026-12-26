# Plan 1 kroku: mesa (Etap 4B — integracja Gallium `sgx` z `The1TrueJoe/powervr_sgx`)
- Stan po `boot-3e28d056/mesa-probe.txt` (`b277-273e954`):
  - **Etap 4A PASS**: `SGX_WINSYS_PD10=PASS CORE=0x01160000 REV=0x00010100 VA_BITS=28 BO_VA=0x00b23000 MMAP=1`
  - **Etap 4A PASS**: `MESA_SMOKE=PASS PLATFORM=gbm EGL=1.4 VENDOR="Mesa/X.org" RENDERER="softpipe" VERSION="OpenGL ES 3.1 Mesa 22.3.6"`
- Cel Etapu 4B: zastąpić `softpipe` sprzętowym Gallium driverem `sgx` (`NIR -> USSE`) dla SGX531 (`0x01160000 rev 0x00010100`) podłączonym do `pd10-sgx-probe.ko` przez `sgx_winsys_pd10`.
- Zakres kroku 4B.1: `current/payload/Dockerfile.mesa`, `current/payload/mesa/build-mesa.sh` (oraz adapter `winsys/sgx/drm` dla `pd10-sgx-uapi.h`).
- Zmiana:
  1. W `build-mesa.sh` dodać opcję pobrania/wklejenia `src/gallium/drivers/sgx`, `src/gallium/winsys/sgx/drm`, `src/sgx` z `The1TrueJoe/powervr_sgx` (lub lokalnego snapshotu) do drzewa Mesy 22.3.6 oraz podpięcia `sgx` do `meson.build` / `targets/dri/target.c` jako `pd10-sgx_dri.so` / `sgx_dri.so`.
  2. Zbudować `sgx_dri.so` z prawdziwym `__driDriverGetExtensions_pd10_sgx` / `__driDriverGetExtensions_sgx` i przetestować `pd10-mesa-smoke` bez `MESA_LOADER_DRIVER_OVERRIDE=kms_swrast`.
- Weryfikacja (host): `bash -n current/payload/mesa/build-mesa.sh`, `python3 current/payload/mesa/test-mesa-build-policy.py`.
- Weryfikacja (PD10): `mesa-probe.txt` -> `RENDERER="PowerVR SGX 531"` (zamiast `softpipe`).
