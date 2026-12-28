# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-6badc01e`, `b338-04b1d19`)**: rozdzielenie `pds_pix_pool`/`pds_vtx_pool` przeszło `heap=6` i `heap=7`, ale `bo_create heap=0 size=6815744 rc=-22` (`~6.5 MiB` > `PD10_SGX_BO_MAX_SIZE` `4 MiB`).
- **Zmieniono**:
  - `current/payload/module/pd10-sgx-probe.c`: podniesiono `PD10_SGX_BO_MAX_SIZE` z `4 MiB` na `8 MiB` (`8U * 1024U * 1024U`).
- **Oczekiwane na urządzeniu**: brak `bo_create heap=0 size=6815744 rc=-22` (i sprawdzenie, czy `dma_alloc_coherent()` nie zwróci `-12`), przejście `nano-home` za `step=surf_ok` do `step=ctx_ok` / `RENDERER=MESA_GLES2`.
- **Następny krok**: build CI/OTA i weryfikacja `mesa-probe.txt`, `home.txt` i `kernel-boot.log`.
