# Modul: drm_kms
- Etap: wdrożono krok `KMS-1` — `CONFIG_DRM_KMS_HELPER=m` + `drm_simple_display_pipe` (`1024x600@60 RGB565`, `card0-DPI-1`) na `/dev/dri/card0` nad `pd10_dpi_flip`.
- Slowa kluczowe logow: drm,kms,pd10-mt6575-display,fb0,lcd,dpi,vsync,vblank,flip,page_flip,dmabuf,prime,card0,sgx
- Ostatni dzialajacy punkt: `boot-3cbff235`: `pd10-mt6575-display` (`1024x600 RGB565`, `vsync=1`, `pd10_dpi_flip`), `drm.ko` załadowany, `STAGE9=MESA_GLES2` (`PRESENT=CPU_RGB565`).
- Ostatnia zmiana: włączono `CONFIG_DRM_KMS_HELPER=m` (bez `DRM_FBDEV_EMULATION`), spakowano i załadowano `drm_kms_helper.ko` w `rebuild.sh`/`prepare.py`/`verify.py`/`init`, dodano `DRIVER_MODESET | DRIVER_ATOMIC`, `drm_simple_display_pipe`, `pd10_kms_dumb_create`, `drm_gem_fb_create`, flip przez `pd10_dpi_flip` + `lastclose` restore `fb0` w `pd10-sgx-probe.c` oraz diagnostykę `card0-DPI-1` w `init`.
- Oczekiwane na urzadzeniu: `DRM_KMS_HELPER=LOADED`, `KMS_DPI_STATUS=connected`, `KMS_DPI_MODES=1024x600`, brak regresji `/dev/fb0` i `nano-home`.
- Nastepny krok: zbudować obraz w CI, wgrać na PD10, zweryfikować `sgx-probe.txt` i przejść do kroku `KMS-2` (zero-copy page-flip + optymalizacja 1-VSYNC w `pd10_dpi_flip`).
