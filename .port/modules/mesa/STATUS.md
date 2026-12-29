# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-0e5a3100`, `b361-772f7d1`)**: `vdm_scan` pokazał puste `c->vdm.bo`, a analiza upstream `sgx_frame530.c` ujawniła, że `SGX530/531` używa ścieżki **`host_tiled`** (`c->ht_job.pb`, 1 MiB aligned, 3D-only bez TA). Dodatkowo w `sgx_pd10_backend.c` brakowało `usse_window_log2=15` + `doutu_offset_bytes=true`, a `sgx_frame530.c` używało 8-słowowego `ds_word()` (SGX530) zamiast 2-słowowego (SGX531).
- **Zmieniono (pełny host-tiled GLES2 na SGX531)**:
  - `pd10-sgx-uapi.h` + `pd10-sgx-probe.c`: dodano `PD10_JOB_FLAG_HOST_TILED`, `pd10_sgx_submit_host_tiled()` i obsługę `s->ht_cur` w `pd10_sgx_run_hw()` (DMS 63 pixel tasks, 10x 32 KiB `USE_CODE_BASE0..9`, `BIF_3D_REQ_BASE`, `ISP_RGN_BASE`, `PDS_EXEC_BASE`, `PIX_EVT_ADDR/DSIZE`); naprawiono `target_bytes = tw*th*4` i `remap_pfn_range` dla BO > 4 MiB.
  - `sgx_pd10_backend.c`: ustawiono `usse_base_index={0,10}`, `usse_window_log2=15`, `doutu_offset_bytes=true`, 1 MiB align dla `HT_PB_ALIGN`, oraz `ht_kick` dla `c->ht_job.pb`.
  - `build-mesa.sh` + `Dockerfile.mesa` (rev 4): patch `ds_word()` w `sgx_frame530.c` na 2-słowowy układ DS0/DS1 SGX531.
- **Oczekiwane na urządzeniu**: prawdziwe rysowanie OpenGL ES 2.0 z Mesy (`ht_kick rc=0 irq=1 bif=00008000/00000000`), płynna 10-sekundowa animacja buddy'ego w `pd10-mesa-mini` (`MINI_MESA=PASS`), brak `FAZA2 RECOVER` i płynny pasek górny w `nano-home`.
- **Następny krok**: build CI (z przebudową Mesy rev 4), instalacja przez OTA **`PEŁNY SYSTEM (BOOT+SYS)`**, weryfikacja `mesa-mini.txt` i `home.txt`.
