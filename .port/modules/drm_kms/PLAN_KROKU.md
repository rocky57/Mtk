# Plan kroku: drm_kms (KMS-6b — wywołanie kms_report_display w kms_flip_direct + usunięcie martwego kms_present_pixels)
Hipoteza: w `boot-a83d73d2` (`b404-cc14648`) `sgx-stage9.txt` i `sgx-summary.txt` raportują już spójnie `PRESENT=DRM_KMS_ZERO_COPY`, ale `sgx-display.txt` zostało na `PRESENT=FB0`, ponieważ w poprzedniej edycji wywołanie `kms_report_display()` trafiło do martwej funkcji `kms_present_pixels()` zamiast do `kms_flip_direct()`, a `kms_present_pixels()` nie zostało usunięte.
Audyt długu technicznego (Rule 3):
- Usunąć martwą funkcję kopiującą `kms_present_pixels()` z `kms-present.h` (nieużywana od `KMS-5` zero-copy).
Zmiany (1 minimalny krok naprawczy):
1. `current/payload/home/kms-present.h`: przenieść wywołanie `kms_report_display();` do `kms_flip_direct()` (zaraz po `kms_flips++`) i usunąć martwą funkcję `kms_present_pixels()`.
Weryfikacja:
- Host: `git diff --check`, `cc -std=c99 -Wall -Wextra -Werror -DNANO_HOST_TEST -x c -fsyntax-only current/payload/home/kms-present.h`, `test-bento-reorg.py`, `test-bento-clock.py`, `test-music-bento.py`.
- PD10: `sgx-display.txt` pokazuje `FORMAT=RGB565 PRESENT=DRM_KMS_ZERO_COPY VSYNC=1 FLIPS>0 BUFFERS=2`.
