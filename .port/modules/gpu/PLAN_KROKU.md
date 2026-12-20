# Plan 1 kroku (gpu)
- Hipoteza: W runie CI `50642477091` (`fe55269`) dodanie `CONFIG_DRM=m` (`drm.ko` bez `strip --strip-unneeded` + wbudowane w `vmlinux` `DMA_SHARED_BUFFER`/`HDMI`/`SYNC_FILE`) przekroczyło twardy limit partycji Recovery `6 291 456 B` nawet po `xz-compact.sh` (`preset=9e`) i `-Os`. Aby zmieścić Etap 4a+4b w 6 MiB Recovery (albo przejść na 512 MiB `SYSTEM` eMMC, który i tak będzie wymagany pod Mesę OpenGL ES 2.0), trzeba odzyskać min. ~300–500 KiB w Recovery lub uruchomić build DRM+SGX na `eMMC`.
- Zakres: `current/payload/rebuild.sh` (bezstratne `arm-linux-gnueabihf-strip --strip-unneeded` na kopiach `.ko` dla initramfs + raport rozmiaru `drm.ko`), `current/payload/prepare.py`, `current/payload/verify.py` (porównanie ze strippowaną kopią) — lub przy wyborze `eMMC`: `current/wrapper.sh.in` i `.github/workflows/build-pd10.yml`.
- Zmiana (Opcja A — najpierw szybki Recovery <= 6 MiB pod Etap 4a+4b):
  1. W `rebuild.sh` przed `gen_init_cpio` strippować kopie wszystkich `.ko` (`arm-linux-gnueabihf-strip --strip-unneeded`) do katalogu staging i dopisać `DRM_KO_BYTES` do `image-size-report.txt`.
  2. W `rebuild.sh` wyłączyć dodatkowo `DRM_DP_AUX_CHARDEV`, `DRM_DP_CEC`, `DRM_DEBUG_FS` i w Recovery `PD10_SGX_PROBE=1` (opcjonalnie) pominąć ciężki `pd10-media` + nieużywany firmware E6 (`WIFI_RAM_CODE_E6` — PD10 to E3 `hw=8a11`), zachowując Wi-Fi, Sambę i `nano-home` (~500–700 KiB zapasu pod 4a+4b).
  3. Alternatywnie (Opcja B — docelowa pod Mesę OpenGL ES 2.0): odblokować `PD10_SGX_PROBE=1` w trybie `eMMC` (`BOOTIMG + SYSTEM`, 512 MiB), gdzie `boot.img` ma ~2,5 MiB zapasu, a hasło Samby/Wi-Fi jest trwałe.
- Weryfikacja:
  1. Host: `bash -n current/payload/rebuild.sh`, `test-sgx-policy.py`, `prepare.py` / `verify.py`.
  2. CI: zielony `build-recovery.yml` (`Recovery <= 6291456 bytes`) lub `build-pd10.yml` z `CONFIG_DRM=m` i `drm.ko`.
