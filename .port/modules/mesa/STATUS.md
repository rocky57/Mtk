# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-22547812`, `b335-2455db9`)**: `pool_alloc heap=6 ... rc=-22` (`-EINVAL`), bo `pd10_sgx_ioctl_bo_create()` odrzuca pojedynczy BO > `4 MiB`.
- **Zmieniono**:
  - `current/payload/mesa/sgx_pd10_backend.c`: rozdzielono `pds_pool` na osobne `pds_pix_pool` i `pds_vtx_pool` po `4 MiB` (`raw_sz=0x400000U`, `win_sz=0x200000U`), z osobnym `d->heap_base[heap]`.
- **Oczekiwane na urządzeniu**: brak `pool_alloc rc=-22/-12`, przejście `eglCreateContext` w `nano-home` (`step=ctx_ok`) i `TA_SUBMIT` z rdzeniem SGX530/531.
- **Następny krok**: weryfikacja `kernel-boot.log`, `mesa-probe.txt` i `home.txt` po kolejnym boocie.
