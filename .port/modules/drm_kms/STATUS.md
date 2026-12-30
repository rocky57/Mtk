# Modul: drm_kms
- Etap: wdrożono krok `KMS-5b` — fix retry `EBUSY` (`8 × 4 ms = 32 ms` > 1 VSYNC) w `kms-present.h` + ochrona `PRESENT=DRM_KMS_ZERO_COPY` w `sgx_summary_mode()`.
- Slowa kluczowe logow: drm,kms,pd10-mt6575-display,fb0,lcd,dpi,vsync,vblank,flip,page_flip,card0,sgx,KMS_FLIP_TEST,PRESENT=DRM_KMS_ZERO_COPY
- Ostatni dzialajacy punkt: `boot-5222b694` (`b401-5799efa`): `DRM KMS active on /dev/dri/card0 1024x600 pitch=2048`, `pd10-dpi` 126 IRQ, `KMS_FLIP_TEST=PASS AVG_US=16559`.
- Ostatnia zmiana: zwiększono budżet retry `EBUSY` z `4` na `8` w `kms-present.h` i zablokowano nadpisywanie `PRESENT=DRM_KMS_ZERO_COPY` na `CPU_RGB565` w `sgx-present.h`.
- Oczekiwane na urzadzeniu: pojedynczy wpis `[nano-home] DRM KMS zero-copy active` w `home.txt` i `PRESENT=DRM_KMS_ZERO_COPY` w `sgx-summary.txt`.
- Nastepny krok: po wgraniu obrazu z `KMS-5` + `KMS-5b` zweryfikować `PRESENT=DRM_KMS_ZERO_COPY` i płynność `nano-home` na PD10.
