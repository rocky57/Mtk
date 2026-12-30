# Plan kroku: drm_kms (KMS-4 — przełączenie prezentacji `nano-home` z `/dev/fb0` na zero-copy DRM KMS `/dev/dri/card0`)
Cel: zastąpić kopiowanie CPU do `/dev/fb0` w `nano-home` sprzętowym double-bufferingiem i `PAGE_FLIP` 60 Hz na `/dev/dri/card0` (z bezpiecznym fallbackiem na `/dev/fb0`).
Dowód z `boot-a62511bf` (`b400-bab8ab0`, `KMS-3`):
- **`KMS_FLIP_TEST=PASS MODE=1024x600 PITCH=2048 FLIPS=4 AVG_US=15895 CRTC=34 CONN=31`** (~63 Hz pełny sprzętowy VSYNC, 100% PASS!).
- `nano-home` nadal używa starego `/dev/fb0` (`PRESENT=CPU_RGB565`), więc nie korzysta jeszcze z działającego `/dev/dri/card0`.
Audyt długu technicznego (Rule 3):
- Ten krok usuwa główny dług integracyjny po `KMS-1..3`: przełącza realny UI (`nano-home`) na zero-copy `/dev/dri/card0`, zostawiając `/dev/fb0` wyłącznie jako awaryjny fallback.
Zmiany (1 krok):
1. Dodać lekki nagłówek `current/payload/home/kms-present.h` (pure C99, bez libdrm): otwiera `/dev/dri/card0`, alokuje 2 dumb BO `1024x600 RGB565` (`CREATE_DUMB` + `MAP_DUMB` + `mmap` + `ADDFB2`), robi `SETCRTC` na `fb[0]`, udostępnia `kms_backbuffer()` i `kms_flip()` (`DRM_MODE_PAGE_FLIP_EVENT` + `poll(80 ms)`/`read()`), a przy zamknięciu czyści i oddaje `fb0`.
2. W `current/payload/home/nano-home.c`: przy starcie spróbować `kms_init(W, H)`; gdy aktywne, `fb_present()` zapisuje/kopiuje wyłącznie do aktywnego back-buffera KMS (dirty-rect lub pełna klatka) i robi sprzętowy `kms_flip()` (0 tearingu, 60 Hz VSYNC), aktualizując `PRESENT=DRM_KMS` w `/run/pd10/sgx-summary.txt`.
Weryfikacja:
- Host: `test-bento-reorg.py`, `test-bento-clock.py`, `test-music-bento.py`, `git diff --check`.
- PD10: płynny obraz bez tearingu w `nano-home`, `PRESENT=DRM_KMS` w `sgx-summary.txt`, brak regresji dotyku/UI/audio.
