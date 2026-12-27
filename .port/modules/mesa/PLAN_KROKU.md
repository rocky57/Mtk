# PLAN KROKU: mesa (Stage 4B.3 — rozmiar TA BO dla pd10_sgx_ioctl_ta_submit)

## Obserwacja (`boot-1e5bbc59/mesa-probe.txt`, `b309-7a1f3ad`)
- `[sgx_pd10] kick seq=2 ta=4 rt=16 64x64 rc=-22 fence=0`.
- Analiza `current/payload/module/pd10-sgx-probe.c:1801`:
  `pd10_sgx_ioctl_ta_submit()` wymaga `bo->size >= pool_off + 768U * 4096U` (~3.1 MiB), podczas gdy Mesa przydziela `c->vdm.bo` jako mały bufor (~64 KiB).

## Plan 1 małego kroku
1. W `current/payload/mesa/sgx_pd10_backend.c` w `pd10_bo_alloc`:
   - Jeśli `heap == SGX_HEAP_GENERAL` i `req.size < 0x320000U` (lub dla `c->vdm.bo`), upewnić się, że `ta_handle` przekazywane do `DRM_IOCTL_PD10_SGX_SUBMIT_JOB` ma rozmiar co najmniej `0x320000U` (albo w `pd10_kick` skopiować strumień VDM do jednorazowo przydzielonego bufora `ta_scratch_bo` o rozmiarze `0x320000U` i przekazać jego `handle`).
   - Podejście z `ta_scratch_bo` w `pd10_kick` nie powiększa każdego BO w `SGX_HEAP_GENERAL` i spełnia `bo->size >= pool_off + 768U * 4096U` w `pd10-sgx-probe.c`.
