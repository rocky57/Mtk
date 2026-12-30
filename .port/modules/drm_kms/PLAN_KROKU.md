# Plan kroku: drm_kms (KMS-2 — `card0-DPI-1` connected/1024x600 + pierwszy sprzętowy test zero-copy KMS `dumb+addfb+setcrtc+page_flip`)
Cel: potwierdzić pełną ścieżkę DRM KMS na `/dev/dri/card0` (`connected`, `1024x600`, `CREATE_DUMB -> MAP_DUMB -> ADDFB2 -> SETCRTC -> PAGE_FLIP` przy 60 Hz 1xVSYNC) z czystym powrotem do `fb0`.
Dowód z `boot-09603650` (`b395-da3814b`, `KMS-1`):
- `DRM_KMS_HELPER=LOADED`, `card0-DPI-1` zarejestrowany, `[drm] Initialized pd10-sgx 0.2.0 20261230`, zero regresji `fb0`/`STAGE6..9` (`PRESENT=CPU_RGB565`).
- `KMS_DPI_STATUS=unknown` i `KMS_DPI_MODES=` puste, bo `pd10_kms_conn_funcs` nie ma `.detect` ani startowego `drm_helper_probe_single_connector_modes()`.
Audyt długu technicznego (Rule 3):
- `pd10_dpi_flip()` ma już 1xVSYNC (60 Hz) z `da3814b`; przed przełączeniem `nano-home`/`sgx-present.h` z `/dev/fb0` (`CPU_RGB565`) na `/dev/dri/card0` musimy zweryfikować realny flip KMS w `pd10-sgx-test`.
Zmiany (1 krok):
1. `current/payload/module/pd10-sgx-probe.c`: dodać `pd10_kms_conn_detect()` (`connector_status_connected`) w `pd10_kms_conn_funcs` oraz wywołanie `drm_helper_probe_single_connector_modes(&s->kms_conn, 1024, 600)` przy inicjalizacji, aby `card0-DPI-1` od razu zgłaszał `status=connected` i `modes=1024x600`.
2. `current/payload/gpu/pd10-sgx-test.c` + `current/payload/init`: dodać opcję `--kms-test` otwierającą `/dev/dri/card0`, tworzącą 2 dumb BO `1024x600 RGB565` (`CREATE_DUMB` + `MAP_DUMB` + `ADDFB2`), wykonującą `SETCRTC` + 2× `PAGE_FLIP` (pomiar czasu w ms -> potwierdzenie 60 Hz ~16.7 ms/flip) i zamykającą `card0` (sprawdzenie `lastclose` restore `fb0`), z logiem `KMS_FLIP_TEST=PASS/FAIL` w `sgx-probe.txt`.
Weryfikacja:
- Host: `test-sgx-policy.py` (kompilacja `pd10-sgx-test.c` pod `-std=c99 -Wall -Wextra -Werror`), `sh -n current/payload/init`, `git diff --check`.
- PD10: `KMS_DPI_STATUS=connected`, `KMS_DPI_MODES=1024x600`, `KMS_FLIP_TEST=PASS` (~16–18 ms/flip = 60 Hz), brak regresji `fb0`/`nano-home` → gotowe do `KMS-3` (przełączenie `nano-home` na zero-copy `/dev/dri/card0`).
