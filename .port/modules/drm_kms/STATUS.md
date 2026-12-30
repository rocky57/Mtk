# Modul: drm_kms
- Etap: wdrożono krok `KMS-2` — `pd10_kms_conn_detect` (`connected`, `1024x600`) + pierwszy sprzętowy test zero-copy `pd10-sgx-test --kms-test` (`CREATE_DUMB -> MAP_DUMB -> ADDFB2 -> SETCRTC -> 2x PAGE_FLIP` + `lastclose` restore `fb0`).
- Slowa kluczowe logow: drm,kms,pd10-mt6575-display,fb0,lcd,dpi,vsync,vblank,flip,page_flip,dmabuf,prime,card0,sgx,KMS_FLIP_TEST
- Ostatni dzialajacy punkt: `boot-09603650` (`b395-da3814b`): `DRM_KMS_HELPER=LOADED`, `card0-DPI-1` dodane, `[drm] Initialized pd10-sgx 0.2.0 20261230`, `STAGE6..9=PASS` (`PRESENT=CPU_RGB565`).
- Ostatnia zmiana: dodano `pd10_kms_conn_detect()` + startowe `drm_helper_probe_single_connector_modes()` w `pd10-sgx-probe.c`, dopisano tryb `--kms-test` w `pd10-sgx-test.c` i jego wywołanie w `init` do `sgx-probe.txt`.
- Oczekiwane na urzadzeniu: `KMS_DPI_STATUS=connected`, `KMS_DPI_MODES=1024x600`, `KMS_FLIP_TEST=PASS MODE=1024x600 PITCH=2048 FLIPS=2 AVG_US=~16700`, brak regresji `fb0`/`nano-home`.
- Nastepny krok: po wgraniu obrazu zweryfikować `KMS_FLIP_TEST=PASS` w `sgx-probe.txt` i przełączyć w `KMS-3` prezentację `nano-home`/`sgx-present.h` z `/dev/fb0` na zero-copy `/dev/dri/card0`.
