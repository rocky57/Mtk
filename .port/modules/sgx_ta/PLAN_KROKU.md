# Plan kroku — sgx_ta (naprawa TA_3D_64x64: ERR=22, BIF, LAST_RGN, PDS/USE dla PBE)
- Hipoteza: W `boot-72a3b8c0` (`b224-d07dbef`) `TA_SUBMIT` działa w 100% (`POOL_NONZERO=54`, 16 wskaźników `00021000..000211c0`), ale `TA_3D_64x64` zwrócił `ERR=22` (`-EINVAL`) w `pd10_draw` zanim doszedł do `pd10_sgx_run_hw`, a sama ścieżka `ta_handle` w `pd10_sgx_run_hw` ma 3 dalsze błędy:
  1. `pd10_draw()` (`pd10-sgx-probe.c:1089-1094`): odrzuca `args->reserved[0] != 0` dla `PD10_SGX_RENDER3D_RED` z `-EINVAL`.
  2. `pd10_sgx_run_hw()` (`pd10-sgx-probe.c:817-819`): błędnie wpisuje `ta_va` (`0x00400000`, PD[1]) do `s->submit_pt_cpu` (PD[0]), co nadpisywałoby `0x00000000..0x003fffff`; `ta_bo` jest już zmapowane w `s->mmu_pd_cpu`.
  3. Brak bitu 31 (`0x80000000`, `LAST_RGN`) na ostatnim nagłówku kafla `(3,3)` (`ta_bo->cpu_addr + 0x1d0b4`).
  4. Nadpisanie `PDS_EXEC_BASE` i `USE_CODE_BASE0` na `ta_bo` odcinało PBE (`s->submit_pds_cpu` / `s->submit_use_cpu`); `PD10_SGX_USE_EOT=0x080` nie koliduje z `TA_PIXEL_USE` (`0x000..0x048`), więc wystarczy skopiować `PBE EOT` (`0x080..0x0ff`) do `ta_bo + 0x19080` i `PBE PDS` (`256 B`) do `ta_bo + 0x1b000`, ustawiając `SGX531_PIX_EVT_ADDR = 0x1b000U`.
- Zakres: `current/payload/module/pd10-sgx-probe.c` (`pd10_draw` + `pd10_sgx_run_hw`).
- Weryfikacja (host): `test-sgx-policy.py`, `test-renderer.py`, `git diff --check`.
- Weryfikacja (PD10): `TA_3D_64x64 ERR=0 IRQ=1 BIF=00008000/00000000 NZ>0` w `sgx-stage6.txt` / `sgx-ta.txt`.
