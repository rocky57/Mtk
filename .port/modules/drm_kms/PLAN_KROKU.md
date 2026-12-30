# Plan kroku: drm_kms (KMS-6 — spójna telemetria KMS w sgx-display/stage9 + usunięcie martwego kms_present_pixels)
Hipoteza: w `boot-74ea6565` (`b403-2556e5a`) `KMS-5`+`KMS-5b` działają czysto na sprzęcie (pojedynczy wpis `[nano-home] DRM KMS zero-copy active on /dev/dri/card0 1024x600 pitch=2048`, `PRESENT=DRM_KMS_ZERO_COPY`, `pd10-dpi` 63 VSYNC IRQ), ale zostały 2 drobne długi techniczne: (1) `sgx-present.h` w procesie potomnym nadpisuje `sgx-display.txt` i `sgx-stage9.txt` starym `PRESENT=CPU_RGB565 VSYNC=0 FLIPS=0`, (2) w `kms-present.h` została nieużywana funkcja kopiująca `kms_present_pixels()` z `KMS-4`.
Audyt długu technicznego (Rule 3):
- `kms-present.h`: usunąć martwe `kms_present_pixels()`, dodać licznik `kms_flips` i lekki zapis `/run/pd10/sgx-display.txt`.
- `sgx-present.h`: przekazać stan `kms_active` (przez `sgx_shared->kms_active` ustawiane przed `fork()` / odświeżane w rodzicu) do procesu SGX.
Zmiany (1 mały krok porządkujący):
1. `current/payload/home/kms-present.h`: usunąć `kms_present_pixels()`, zliczać `kms_flips` w `kms_flip_direct()` i dodać `kms_report_display()` zapisujące `FORMAT=RGB565 PRESENT=DRM_KMS_ZERO_COPY VSYNC=1 FLIPS=<n> BUFFERS=2` do `/run/pd10/sgx-display.txt` (na 1. flipie i co 30 flipów).
2. `current/payload/home/sgx-present.h`: dodać pole `unsigned kms_active;` w `struct pd10_scene_shared`, ustawiać je w rodzicu przed `fork()` i po zmianie `kms_active`; w dziecku przy `sgx_shared->kms_active` raportować `PRESENT=DRM_KMS_ZERO_COPY` w `sgx-stage9.txt` i nie nadpisywać `sgx-display.txt` wartością `CPU_RGB565`.
3. `current/payload/home/nano-home.c`: wywoływać `kms_report_display()` po udanym `kms_flip_direct()`.
Weryfikacja:
- Host: `git diff --check`, `cc -std=c99 -Wall -Wextra -Werror -DNANO_HOST_TEST -x c -fsyntax-only current/payload/home/kms-present.h`, `test-bento-reorg.py`, `test-bento-clock.py`, `test-music-bento.py`.
- PD10: `sgx-display.txt` pokazuje `PRESENT=DRM_KMS_ZERO_COPY VSYNC=1 FLIPS>0`, a `sgx-stage9.txt` i `sgx-summary.txt` są spójne (`PRESENT=DRM_KMS_ZERO_COPY`).
