# Plan kroku: drm_kms (KMS-3 — poprawka PAGE_FLIP EBUSY=16 przez DRM_MODE_PAGE_FLIP_EVENT + pomiar 60 Hz)
Cel: uzyskać `KMS_FLIP_TEST=PASS` (2x sprzętowy `PAGE_FLIP` ~16.7 ms = 60 Hz) na `/dev/dri/card0` z czystym powrotem do `fb0`, zamykając weryfikację kernela przed przełączeniem `nano-home` na zero-copy KMS.
Dowód z `boot-1b661e37` (`b398-76abdf1`, `KMS-2`):
- `DRM_KMS_HELPER=LOADED`, `KMS_DPI_STATUS=connected`, `KMS_DPI_MODES=1024x600`, `GETRESOURCES`/`GETCONNECTOR`/`CREATE_DUMB`/`MAP_DUMB`/`mmap`/`ADDFB2`/`SETCRTC` = **100% PASS**.
- `PAGE_FLIP` zwrócił `ERRNO=16` (`EBUSY`), bo wywołano go z `flags=0` zaraz po non-blocking `SETCRTC` bez oczekiwania na `DRM_MODE_PAGE_FLIP_EVENT`.
Audyt długu technicznego (Rule 3):
- `pd10_kms_pipe_update()` już wysyła `drm_crtc_send_vblank_event(crtc, event)` po `pd10_dpi_flip()` (1xVSYNC 60 Hz); brakowało tylko użycia `DRM_MODE_PAGE_FLIP_EVENT` + `poll()`/`read()` po stronie klienta KMS oraz wyłączenia nieblokującego wyścigu po `SETCRTC`.
Zmiany (1 krok):
1. `current/payload/gpu/pd10-sgx-test.c` (`run_kms_test`): w `PAGE_FLIP` ustawić `flags = 1` (`DRM_MODE_PAGE_FLIP_EVENT`), po każdym flipie odebrać zdarzenie `drm_event_vblank` przez `poll(fd, 200 ms)` + `read(fd, ...)` (oraz krótkie `usleep(20000)` / retry na `EBUSY` tuż po `SETCRTC`), zmierzyć `AVG_US` dla 4 flipów i wypisać `KMS_FLIP_TEST=PASS ... FLIPS=4 AVG_US=...`.
Weryfikacja:
- Host: `test-sgx-policy.py` (`-std=c99 -Wall -Wextra -Werror`), `git diff --check`.
- PD10: `KMS_FLIP_TEST=PASS MODE=1024x600 PITCH=2048 FLIPS=4 AVG_US=~16700`, brak regresji `fb0`/`nano-home` → następny krok to przełączenie `nano-home`/`sgx-present.h` z `CPU_RGB565` na zero-copy `/dev/dri/card0`.
