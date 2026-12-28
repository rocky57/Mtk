# Plan kroku diagnostyczno-naprawczego: mesa (`pool_alloc heap=7 size=1835008 rc=-12`)

## Hipoteza
`heap=6` (`PDSPIXEL`) alokuje `1835008` B (1.75 MiB) i `heap=7` (`PDSVERTEX`) również alokuje `1835008` B (1.75 MiB) — razem ~3.5 MiB, co przekracza obecne wspólne okno `2 MiB` (`win_sz=0x200000U`) w `pds_pool` i daje `rc=-12` (`-ENOMEM`).

## Zakres zmian
1. `current/payload/mesa/sgx_pd10_backend.c` (`pd10_bo_alloc()`): zwiększyć `pds_pool` do `raw_sz=0x800000U` (8 MiB) i `win_sz=0x400000U` (4 MiB), aby zmieścić oba pierścienie `PDSPIXEL` + `PDSVERTEX` (~3.5 MiB).

## Weryfikacja
- Host: `python3 current/payload/mesa/test-mesa-build-policy.py`.
- Sprzęt: brak `pool_alloc ... rc=-12`, przejście `eglCreateContext` w `nano-home` (`step=ctx_ok`) i `TA_SUBMIT` z rdzeniem SGX530/531 w `kernel-boot.log`.
