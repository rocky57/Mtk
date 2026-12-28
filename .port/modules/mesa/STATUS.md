# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-65a07bf2`, `b334-b9408f2`)**: `heap=6` (`PDSPIXEL`, 1.75 MiB) przeszedł, ale `heap=7` (`PDSVERTEX`, 1.75 MiB) przekroczył wspólne okno `2 MiB` w `pds_pool` (`rc=-12`).
- **Zmieniono**:
  - `current/payload/mesa/sgx_pd10_backend.c` (`pd10_bo_alloc()`): zwiększono `pds_pool` do `raw_sz=0x800000U` (8 MiB) i `win_sz=0x400000U` (4 MiB).
- **Oczekiwane na urządzeniu**: brak `pool_alloc ... rc=-12`, przejście `eglCreateContext` w `nano-home` (`step=ctx_ok`) i `TA_SUBMIT` z rdzeniem SGX530/531.
- **Następny krok**: weryfikacja `kernel-boot.log`, `mesa-probe.txt` i `home.txt` po kolejnym boocie.
