# Plan kroku: drm_kms (KMS-5b — fix EBUSY retry > 1 VSYNC + nie nadpisywać PRESENT=DRM_KMS_ZERO_COPY)
Hipoteza: w `boot-5222b694` (`b401-5799efa`) `DRM KMS` odpalił się poprawnie (`[nano-home] DRM KMS active ... 1024x600 pitch=2048`, `pd10-dpi` 126 IRQ, `AVG_US=16559`), ale: (1) `sgx_summary_mode()` nadpisało `PRESENT=DRM_KMS*` z powrotem na `CPU_RGB565`, (2) pętla `EBUSY` w `kms-present.h` miała `4 × 4 ms = 16 ms < 16.559 ms` (1 VSYNC), przez co potrafiła zamknąć i ponownie otworzyć KMS (2× wpis w `home.txt`).
Audyt długu technicznego (Rule 3):
- `sgx_summary_mode()` i `sgx-desktop.h` nie wiedziały o `kms_active`, przez co raportowały stary `PRESENT=CPU_RGB565` mimo aktywnego KMS.
Zmiany (1 mały krok naprawczy):
1. `current/payload/home/kms-present.h`: zwiększyć limit retry `EBUSY` w `kms_flip_direct()` (i `kms_present_pixels()`) z `4` do `8` (`8 × 4 ms = 32 ms` > 1 pełny okres VSYNC 16.6 ms).
2. `current/payload/home/sgx-present.h`: w `sgx_summary_mode()` jeśli `kms_active` jest ustawione, zapisywać `PRESENT=DRM_KMS_ZERO_COPY` zamiast nadpisywać go `CPU_RGB565`.
Weryfikacja:
- Host: `git diff --check`, `cc -std=c99 -Wall -Wextra -Werror -DNANO_HOST_TEST -x c -fsyntax-only current/payload/home/kms-present.h`, `test-bento-reorg.py`, `test-bento-clock.py`, `test-music-bento.py`.
- PD10 (po wgraniu obrazu z `1184da4` + `KMS-5b`): pojedynczy wpis `[nano-home] DRM KMS zero-copy active` w `home.txt` i `PRESENT=DRM_KMS_ZERO_COPY` w `sgx-summary.txt`.
