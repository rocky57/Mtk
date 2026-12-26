# Plan 1 kroku: mesa (Etap 4B.2 — `dri_gbm.so` i `GBM_BACKENDS_PATH` dla Mesy 26.2.5)
- Hipoteza: W `boot-510d8db4/mesa-probe.txt` (`b285-f24efd7`) Mesa 26.2.5 (`sgx`) nie znajduje `/usr/lib/gbm/dri_gbm.so` (`MESA-LOADER: failed to open dri: /usr/lib/gbm/dri_gbm.so`), ponieważ `build-mesa.sh` nie kopiuje `dri_gbm.so` z `stage/usr/lib/gbm/` do `$OUT_DIR/lib/`, a `init` nie ustawia `GBM_BACKENDS_PATH`.
- Zakres: `current/payload/mesa/build-mesa.sh`, `current/payload/init`.
- Zmiana:
  1. W `current/payload/mesa/build-mesa.sh` skopiować `dri_gbm.so` z `$OUT_DIR/stage/usr/lib/gbm/dri_gbm.so` do `$OUT_DIR/lib/dri_gbm.so`.
  2. W `current/payload/init` ustawić `GBM_BACKENDS_PATH="/run/pd10/ota/lib:/var/lib/pd10-ota/active/lib:/lib/pd10-mesa"` oraz usunąć wymuszenie `kms_swrast` dla `MESA_LOADER_DRIVER_OVERRIDE` (żeby ładował się `sgx`).
- Weryfikacja (host): `bash -n current/payload/mesa/build-mesa.sh`, `sh -n current/payload/init`, `python3 current/payload/mesa/test-mesa-build-policy.py`.
- Weryfikacja (PD10): `mesa-probe.txt` bez błędu `dri_gbm.so`.
