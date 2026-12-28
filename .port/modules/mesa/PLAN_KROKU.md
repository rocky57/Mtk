# Plan kroku diagnostyczno-naprawczego: mesa (`pool_alloc heap=6 size=1835008 rc=-12`)

## Hipoteza
Po przełączeniu `sgx_core.c` na SGX530/531 `sgx_frame.c` alokuje `heap=6` (`SGX_HEAP_PDSPIXEL`) o rozmiarze `1835008` B (~1.75 MiB), co przekracza obecne okno `1 MiB` w `pds_pool` (`pd10_pool_alloc` zwraca `-ENOMEM` `-12`) i blokuje zarówno `pd10-mesa-smoke`, jak i `eglCreateContext` w `nano-home` (po `step=surf_ok`).

## Zakres zmian
1. `current/payload/mesa/sgx_pd10_backend.c` (`pd10_bo_alloc()`): zwiększyć `pds_pool` z `raw_sz=0x200000U / win_sz=0x100000U` na `raw_sz=0x400000U / win_sz=0x200000U` (4 MiB bufor, 2 MiB wyrównane okno dla `PDSPIXEL`/`PDSVERTEX`).

## Weryfikacja
- Host: `python3 current/payload/mesa/test-mesa-build-policy.py`.
- Sprzęt: brak `pool_alloc ... rc=-12`, przejście `eglCreateContext` w `nano-home` (`step=ctx_ok`) oraz `TA_SUBMIT` z nowym rdzeniem SGX530/531 w `kernel-boot.log`.
