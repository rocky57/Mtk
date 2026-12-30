# Modul: drm_kms
- Etap: **DONE (`KMS-1`..`KMS-6b` zweryfikowane na sprzęcie PD10)**.
- Slowa kluczowe logow: drm,kms,pd10-mt6575-display,fb0,lcd,dpi,vsync,vblank,flip,page_flip,card0,sgx,KMS_FLIP_TEST,PRESENT=DRM_KMS_ZERO_COPY
- Ostatni dzialajacy punkt: `boot-b35ac74e` (`b405-87261b0`): `FORMAT=RGB565 PRESENT=DRM_KMS_ZERO_COPY VSYNC=1 FLIPS=480 BUFFERS=2`, `FRAMES=150`, pojedynczy start zero-copy na `/dev/dri/card0`, brak regresji.
- Ostatnia zmiana: usunięto martwe `kms_present_pixels()` i podpięto `kms_report_display()` w `kms_flip_direct()`.
- Nastepny krok: brak otwartych błędów; moduł gotowy (ewentualna przyszła praca: bezpośredni EGL->DRM scanout).
