# Modul: drm_kms
- Etap: wdrożono krok `KMS-5` — prawdziwe zero-copy w `nano-home` (rysowanie wprost do `kms_map[kms_back]` + buffer-age dirty sync + sprzętowy `PAGE_FLIP` 60 Hz na `/dev/dri/card0`, 0× pełnego `memcpy`).
- Slowa kluczowe logow: drm,kms,pd10-mt6575-display,fb0,lcd,dpi,vsync,vblank,flip,page_flip,card0,sgx,KMS_FLIP_TEST,PRESENT=DRM_KMS_ZERO_COPY
- Ostatni dzialajacy punkt: `boot-a62511bf` (`b400-bab8ab0`): `KMS_FLIP_TEST=PASS MODE=1024x600 PITCH=2048 FLIPS=4 AVG_US=15895 CRTC=34 CONN=31`.
- Ostatnia zmiana: w `kms-present.h` dodano `kms_prepare_backbuffer()` (synchronizacja wyłącznie `prev_dirty` z `front -> back`) i `kms_flip_direct()` (`PRESENT=DRM_KMS_ZERO_COPY`), a w `nano-home.c` zamieniono `pixels` na wskaźnik przełączany na aktywny back-buffer KMS (z bezpiecznym fallbackiem `pixels_ram` + `/dev/fb0`).
- Oczekiwane na urzadzeniu: `PRESENT=DRM_KMS_ZERO_COPY` w `sgx-summary.txt`, brak tearingu, zauważalnie niższe zużycie CPU przy animacjach i przewijaniu.
- Nastepny krok: po wgraniu obrazu zweryfikować `PRESENT=DRM_KMS_ZERO_COPY` oraz płynność `nano-home` na PD10.
