# Plan kroku diagnostyczno-naprawczego: mesa (`BIF_FAULT=00000000` przy `pds=0`)

## Hipoteza
`pds=0` w `boot-0596c991` powoduje `BIF_FAULT=00000000` (`pds_pc=00000000`), ponieważ `SGX531_PDS_EXEC_BASE` nie może wynosić `0`. Wcześniejsze `BIF_FAULT=01459000` (`boot-e9c81701`) wynikało z tego, że `heap_base[SGX_HEAP_PDSPIXEL/PDSVERTEX]` nie było ustawione na bazę `1 MiB` (`kb->gpu_va & ~0xFFFFFU`), więc `sgx_frame.c` wpisywał pełny VA zamiast offsetu względem `PDS_EXEC_BASE`.

## Zakres zmian
1. `current/payload/mesa/sgx_pd10_backend.c` (`pd10_bo_alloc()`): dla `SGX_HEAP_PDSPIXEL` i `SGX_HEAP_PDSVERTEX` ustawiać `d->heap_base[heap] = kb->gpu_va & ~0xFFFFFU` (analogicznie do `PIXSHADER`/`VTXSHADER`).
2. `current/payload/mesa/sgx_pd10_backend.c` (`pd10_kick()`): przywrócić `req.pds_va = c->dev->heap_base[SGX_HEAP_PDSVERTEX] ? c->dev->heap_base[SGX_HEAP_PDSVERTEX] : (c->pds_pix.bo.va & ~0xFFFFFU)`.

## Weryfikacja
- Host: `python3 current/payload/mesa/test-mesa-build-policy.py`.
- Sprzęt: w `kernel-boot.log` dla `ta=13` oczekiwane `TA_SUBMIT done: ret=0 irq=1 BIF=00008000/00000000 pds_pc > 0`.
