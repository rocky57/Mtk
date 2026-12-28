# Plan kroku: mesa (fix r3d_ret=-22 na 1024x600 + pakowanie pd10-mesa-mini + VDM)

- **Log sprzętowy**: `boot-e0915b04` (`b358-dd11092`, flash USB):
  - Pasek górny rozwija się 15 s klatka po klatce, bo każda klatka `1024x600` zwraca `submit_job: r3d_ret=-22` i odpala pełny reset `FAZA2 RECOVER` w `pd10-sgx-probe.c:1233-1244` (`has_ta_layout` wymaga `reserved[0] != 0`, a `pd10_kick` zeruje `ta_handle` przy `empty_vdm=1`).
  - `pd10-mesa-mini` w ogóle nie trafiło do `system-rootfs.cpio` ani OTA, bo nie było dopisane w `prepare.py:95` ani `ota-github.h:169,834`.
- **Zakres**:
  - `current/payload/module/pd10-sgx-probe.c` (`pd10_draw` linie 1233–1245)
  - `current/payload/mesa/sgx_pd10_backend.c` (`pd10_kick` log pierwszego niezerowego offsetu w `ta_bo->cpu`)
  - `current/payload/prepare.py` + `current/payload/nanonet/ota-github.h` (dodanie `/bin/pd10-mesa-mini`)
- **Zmiana (1 krok)**:
  1. W `pd10_draw()` obsłużyć `args->reserved[1]` (`1024x600`) również przy `args->reserved[0] == 0` (użyć `clear_frame` -> `pd10_layout` + `pd10_frame_state`), eliminując `r3d_ret=-22` i pętlę `FAZA2 RECOVER`.
  2. W `sgx_pd10_backend.c` przy `empty_vdm=1` zalogować pierwszy niezerowy offset w `ta_bo->cpu`.
  3. W `prepare.py` i `ota-github.h` dodać `pd10-mesa-mini` analogicznie do `pd10-mesa-smoke`.
- **Weryfikacja**:
  - Host: `test-mesa-build-policy.py`, `test-sgx-ui.py`, `git diff --check`.
  - PD10: brak `r3d_ret=-22` i `FAZA2 RECOVER`, płynny pasek górny, `mesa-mini.txt` obecne z `MINI_MESA=PASS`.
