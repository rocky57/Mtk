# Plan kroku: drm_kms (DONE — zweryfikowano KMS-6b na sprzęcie)
Status: zakończony — brak wymaganych zmian w kodzie.
Dowód z `boot-b35ac74e` (`b405-87261b0`):
- `home.txt`: pojedynczy wpis `[nano-home] DRM KMS zero-copy active on /dev/dri/card0 1024x600 pitch=2048`.
- `sgx-summary.txt`: `RENDERER=MESA_GLES2`, `PRESENT=DRM_KMS_ZERO_COPY`.
- `sgx-stage9.txt`: `RENDERER=MESA_GLES2 PRESENT=DRM_KMS_ZERO_COPY CPU_WIDGETS=1 FRAMES=150`.
- `sgx-display.txt`: `FORMAT=RGB565 PRESENT=DRM_KMS_ZERO_COPY VSYNC=1 FLIPS=480 BUFFERS=2`.
- `unified.txt`: aktywne przerwania `pd10-dpi` (`MT_SYSIRQ 11 Level`), usunięty martwy kod `kms_present_pixels()`.
Następny opcjonalny etap (osobna decyzja): bezpośredni scanout EGL/Mesa na `DRM KMS` bez pośredniego kopiowania.
