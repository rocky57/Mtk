# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-6e66cdd4`, `b331-80d65f5`)**: `BIF=00008000/00000000` (czysty!), brak `Assertion 'v <= max'`, ale `TA_SUBMIT done: ret=-110` (`pds_pc=0012c05c`), bo `sgx_core.c` mapował `0x01160000` na `&sgx_cores[0]` (SGX545).
- **Zmieniono**:
  - `current/payload/mesa/build-mesa.sh`: wybór wpisu `531`/`530`/`host_tiled` w `sgx_cores[]` zamiast `&sgx_cores[0]`.
  - `current/payload/home/mesa-gl.h`: trace etapów z `fflush(stderr)` w `mesa_gl_init()`.
- **Oczekiwane na urządzeniu**: `RENDERER` wskazujący SGX530/531, `TA_SUBMIT done: ret=0 irq=1`, oraz widoczny trace `[mesa-gl] step=...` w `home.txt`.
- **Następny krok**: weryfikacja `kernel-boot.log`, `mesa-probe.txt` i `home.txt` po kolejnym boocie.
