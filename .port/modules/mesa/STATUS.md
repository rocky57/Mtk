# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-42a72605`, `b332-c352edf`)**: `mesa-probe.txt` nadal raportował `SGX545` (regex `build-mesa.sh` nie trafił w `sgx_cores[]`), a `nano-home` doszedł do `step=egl_init_ok`.
- **Zmieniono**:
  - `current/payload/mesa/build-mesa.sh`: wyszukiwanie `.name` w `sgx_core.c` (`531`/`530`/`535`) i wydruk listy rdzeni w logu buildu.
  - `current/payload/home/mesa-gl.h`: trace `step=cfg_ok`, `step=surf_ok`, `step=ctx_ok`, `step=winsurf_ok` z `fflush(stderr)`.
- **Oczekiwane na urządzeniu**: właściwy `RENDERER` w `mesa-probe.txt` i dokładny krok po `egl_init_ok` w `home.txt`.
- **Następny krok**: weryfikacja logów po kolejnym boocie.
