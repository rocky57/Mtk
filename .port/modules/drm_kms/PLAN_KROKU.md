# Plan kroku: drm_kms (KMS-1 — `drm_kms_helper.ko` + `drm_simple_display_pipe` na `/dev/dri/card0` nad `pd10_dpi_flip`)
Cel: udostępnić sprzętowy DRM KMS (`1024x600@60 RGB565`, `card0-DPI-1`, `dumb_create` + `fb_create` + VSYNC `page_flip`) na `/dev/dri/card0` bez naruszania wczesnej konsoli `simplefb` (`/dev/fb0`).
Dowód z `boot-3cbff235`:
- `pd10-mt6575-display` już obsługuje DPI (`1024x600 RGB565`, `base=1fac0000`, `pitch=2048`, `vsync=1`) i eksportuje `pd10_dpi_flip(addr, &seq)`.
- `drm.ko` ładuje się poprawnie (`drm_core_init=0`), a `pd10-sgx` rejestruje `/dev/dri/card0` + `renderD128`, ale tylko jako `DRIVER_GEM | DRIVER_RENDER` (brak `CONFIG_DRM_KMS_HELPER=m` i `DRIVER_MODESET | DRIVER_ATOMIC`), więc Mesa działa w trybie `PRESENT=CPU_RGB565`.
Zakres i zmiany (1 bezpieczny krok, bez usuwania `/dev/fb0`):
1. `current/payload/rebuild.sh` + `prepare.py` + `verify.py` + `init`: włączyć `CONFIG_DRM_KMS_HELPER=m` (przy zachowaniu wyłączonego `CONFIG_DRM_FBDEV_EMULATION`), spakować `drm_kms_helper.ko` obok `drm.ko` i ładować przed `pd10-sgx-probe`.
2. `current/payload/module/pd10-sgx-probe.c`: dodać `DRIVER_MODESET | DRIVER_ATOMIC` oraz `drm_simple_display_pipe` (`1024x600@60`, `DRM_FORMAT_RGB565`, `DRM_MODE_CONNECTOR_DPI`), `.dumb_create` (na `pd10_sgx_bo`), `.fb_create` (`drm_gem_fb_create`), a w `pipe->update` wywoływać `pd10_dpi_flip(bo->dma_addr, &seq)` + `drm_crtc_send_vblank_event()` (na `disable`/`lastclose` bezpieczny powrót na `FB_BASE=0x1fac0000`).
3. `current/payload/init`: dopisać odczyt diagnostyczny `/sys/class/drm/card0-DPI-1/status`, `modes` i `enabled` do `sgx-probe.txt`.
Weryfikacja:
- Host: `test-sgx-policy.py`, `test-ci.py`, `git diff --check`.
- PD10: `drm_kms_helper` załadowany, `/sys/class/drm/card0-DPI-1/status=connected`, `modes=1024x600`, `fb0`/`nano-home` działają bez regresji, a `/dev/dri/card0` jest gotowe pod zero-copy KMS/GBM w kolejnym kroku (`KMS-2`).
