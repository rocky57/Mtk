# Plan kroku: mesa (SGX531, Linux 5.19)

- **Log sprzętowy**: `boot-6badc01e` (`b338-04b1d19`, `RUNTIME_REVISION=v32.21`)
- **Hipoteza**: Rozdzielenie `pds_pix_pool` i `pds_vtx_pool` przeszło `heap=6` i `heap=7`, a teraz `sgx_pd10_backend.c` zatrzymuje się na pierwszym BO dla `SGX_HEAP_GENERAL` (`bo_create heap=0 size=6815744 rc=-22`, ~6.5 MiB), które przekracza limit `PD10_SGX_BO_MAX_SIZE` (4 MiB) w `pd10-sgx-probe.c`.
- **Zakres**:
  - `current/payload/module/pd10-sgx-probe.c` (linia 103: `PD10_SGX_BO_MAX_SIZE`)
- **Zmiana (1 mały krok)**:
  - Podnieść `PD10_SGX_BO_MAX_SIZE` z `(4U * 1024U * 1024U)` na `(8U * 1024U * 1024U)` (8 MiB), aby `pd10_sgx_ioctl_bo_create()` przepuścił alokację `heap=0 size=6815744` (`~6.5 MiB`) z zachowaniem ochrony zakresu MMU i `dma_alloc_coherent()`.
- **Weryfikacja**:
  - Na hoście: `python3 current/payload/mesa/test-mesa-build-policy.py` (oraz build modułu w CI).
  - Na urządzeniu: w `mesa-probe.txt` brak `bo_create heap=0 size=6815744 rc=-22` i brak `context creation failed`; w `home.txt` przejście za `step=surf_ok` do `step=ctx_ok` / `RENDERER=MESA_GLES2`; w `kernel-boot.log` `TA_SUBMIT done: ret=0` i sprawdzenie `r3d_ret` / `CLEAR_RGB`.
