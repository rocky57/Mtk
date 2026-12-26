# Plan 1 kroku: mesa (Etap 4B — `__driDriverExtensions` w `sgx_dri.so`)
- Hipoteza: W `boot-c752914b/mesa-probe.txt` (`b273-246ad87`) `SGX_WINSYS_PD10=PASS CORE=0x01160000 REV=0x00010100 VA_BITS=28 BO_VA=0x00b23000 MMAP=1` przeszło na sprzęcie, ale Mesa loader odrzucił `pd10-sgx_dri.so` komunikatem:
  `MESA-LOADER: driver exports no extensions (/run/pd10/mesa-dri/pd10-sgx_dri.so: undefined symbol: __driDriverExtensions)`
  ponieważ `sgx_dri.so` nie ma podpiętego `gallium/targets/dri` (symbolu `__driDriverExtensions` / `__driDriverGetExtensions_sgx`).
- Zakres: `current/payload/mesa/build-mesa.sh` (+ ewentualnie `current/payload/mesa/sgx_dri_stub.c` lub integracja `The1TrueJoe/powervr_sgx` `src/gallium/drivers/sgx` + `targets/dri`).
- Zmiana:
  1. Sprawdzić jak `mesa/build-mesa.sh` buduje `sgx_dri.so` i podpiąć `sgx` pod `src/gallium/targets/dri/target.c` (`__driDriverExtensions`) albo zintegrować `src/gallium/drivers/sgx` z `The1TrueJoe/powervr_sgx`.
  2. Zweryfikować w `mesa-probe.txt`, że `MESA-LOADER` ładuje `pd10-sgx_dri.so` bez `undefined symbol: __driDriverExtensions`.
- Weryfikacja (host): `bash -n current/payload/mesa/build-mesa.sh`, `python3 current/payload/mesa/test-mesa-build-policy.py`.
- Weryfikacja (PD10): `mesa-probe.txt` -> `MESA_SMOKE=PASS`.
