# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-9ee94921`, `b333-02bb6d1`)**: po przełączeniu na rdzeń SGX530/531 `sgx_frame.c` alokuje `heap=6` o rozmiarze `1835008` B (~1.75 MiB), co przekroczyło okno `1 MiB` w `pds_pool` (`rc=-12`) i zablokowało `pd10-mesa-smoke` oraz `eglCreateContext` w `nano-home` (po `step=surf_ok`).
- **Zmieniono**:
  - `current/payload/mesa/sgx_pd10_backend.c` (`pd10_bo_alloc()`): zwiększono `pds_pool` do `raw_sz=0x400000U` (4 MiB) i `win_sz=0x200000U` (2 MiB).
- **Oczekiwane na urządzeniu**: brak `pool_alloc ... rc=-12`, przejście `eglCreateContext` w `nano-home` (`step=ctx_ok`) i `TA_SUBMIT` z rdzeniem SGX530/531.
- **Następny krok**: weryfikacja `kernel-boot.log`, `mesa-probe.txt` i `home.txt` po kolejnym boocie.
