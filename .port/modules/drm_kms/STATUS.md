# Modul: drm_kms
- Etap: wdrożono krok `KMS-3` — `DRM_MODE_PAGE_FLIP_EVENT` + odbiór zdarzenia vblank przez `poll()`/`read()` (4 flipy + retry na `EBUSY` po `SETCRTC`) w `pd10-sgx-test.c`.
- Slowa kluczowe logow: drm,kms,pd10-mt6575-display,fb0,lcd,dpi,vsync,vblank,flip,page_flip,dmabuf,prime,card0,sgx,KMS_FLIP_TEST
- Ostatni dzialajacy punkt: `boot-1b661e37` (`b398-76abdf1`): `DRM_KMS_HELPER=LOADED`, `KMS_DPI_STATUS=connected`, `KMS_DPI_MODES=1024x600`, `GETRESOURCES`/`GETCONNECTOR`/`CREATE_DUMB`/`MAP_DUMB`/`mmap`/`ADDFB2`/`SETCRTC` = PASS (`PAGE_FLIP` `ERRNO=16` `EBUSY` przy `flags=0`).
- Ostatnia zmiana: w `run_kms_test()` (`pd10-sgx-test.c`) ustawiono `flags=1` (`DRM_MODE_PAGE_FLIP_EVENT`), dodano odbiór zdarzenia vblank przez `poll(200 ms)` + `read()` i pomiar `AVG_US` dla 4 flipów.
- Oczekiwane na urzadzeniu: `KMS_FLIP_TEST=PASS MODE=1024x600 PITCH=2048 FLIPS=4 AVG_US=~16700`, brak regresji `fb0`/`nano-home`.
- Nastepny krok: po `KMS_FLIP_TEST=PASS` przełączyć w `KMS-4` prezentację `nano-home`/`sgx-present.h` z `/dev/fb0` (`CPU_RGB565`) na zero-copy `/dev/dri/card0`.
