# Plan kroku diagnostyczno-naprawczego: mesa (`pool_alloc heap=6 rc=-22` dla 8 MiB)

## Hipoteza
`pd10_sgx_ioctl_bo_create()` w kernelu odrzuca pojedynczy BO > `4 MiB` z `-EINVAL` (`-22`), więc wspólna `pds_pool` o rozmiarze `8 MiB` (`0x800000U`) nie może się zaalokować.

## Zakres zmian
1. `current/payload/mesa/sgx_pd10_backend.c`: rozdzielić `pds_pool` na dwie osobne pule po `4 MiB` (`raw_sz=0x400000U`, `win_sz=0x200000U`): `pds_pix_pool` (dla `SGX_HEAP_PDSPIXEL`) i `pds_vtx_pool` (dla `SGX_HEAP_PDSVERTEX`), z osobnym `d->heap_base[heap] = pool->base_va` oraz `munmap` w `pd10_dev_destroy()`.

## Weryfikacja
- Host: `python3 current/payload/mesa/test-mesa-build-policy.py`.
- Sprzęt: brak `pool_alloc ... rc=-22/-12`, przejście `eglCreateContext` w `nano-home` (`step=ctx_ok`) i `TA_SUBMIT` z rdzeniem SGX530/531 w `kernel-boot.log`.
