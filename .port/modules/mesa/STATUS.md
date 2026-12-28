# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-e0915b04`, `b358-dd11092`)**: `nano-home` już nie wisi (`RENDERER=MESA_GLES2 FRAMES=30`, `state=S`), ale każda klatka `1024x600` zwracała `submit_job: r3d_ret=-22` i robiła `FAZA2 RECOVER` (pasek górny rozwijał się 15 s), a `pd10-mesa-mini` nie trafiło do obrazu (`prepare.py` go nie pakowało).
- **Zmieniono**:
  - `current/payload/module/pd10-sgx-probe.c`: w `pd10_draw()` obsłużono `args->reserved[1]` (`1024x600`) również bez `ta_handle` (`reserved[0] == 0`) przez lokalny `clear_frame` (`pd10_layout` + `pd10_frame_state`), eliminując `r3d_ret=-22` i `FAZA2 RECOVER`.
  - `current/payload/mesa/sgx_pd10_backend.c`: dodano skan pierwszego niezerowego offsetu `ta_bo->cpu` (`vdm_scan`) przy `empty_vdm=1`.
  - `current/payload/prepare.py` + `current/payload/nanonet/ota-github.h`: dodano `/bin/pd10-mesa-mini` do `unified-rootfs.list` i OTA (`OTA_MAX_ITEMS=14`).
- **Oczekiwane na urządzeniu**: koniec `r3d_ret=-22` i `FAZA2 RECOVER`, płynny pasek górny, `kick ... rc=0` oraz `mesa-mini.txt` z `MINI_MESA=PASS`.
- **Następny krok**: zweryfikować `boot-*` (`home.txt` + `vdm_scan`, `mesa-mini.txt`, `kernel-boot.log`).
