# Plan kroku: drm_kms (KMS-5 — prawdziwe zero-copy: rysowanie wprost do back-buffera KMS + buffer-age dirty sync)
Cel: wyeliminować kopiowanie pełnej klatki `1,23 MB` (`memcpy(pixels -> kms_map)`) w `nano-home` poprzez bezpośrednie rysowanie w zmapowanym dumb BO `/dev/dri/card0` i sprzętowy `PAGE_FLIP` 60 Hz.
Dowód z `boot-a62511bf` (`KMS-3`):
- `KMS_FLIP_TEST=PASS MODE=1024x600 PITCH=2048 FLIPS=4 AVG_US=15895` (`PITCH == W * 2` = dokładny layout `pixels[]`).
Zmiany:
1. `current/payload/home/kms-present.h`: dodać `kms_prepare_backbuffer(w, h, full_redraw)` (buffer-age: kopiuje z `front -> back` wyłącznie poprzedni zmieniony prostokąt `prev_dirty`, np. 12 KB dla animacji zamiast 1,23 MB) oraz `kms_flip_direct(x0, y0, x1, y1)` zapisujące `PRESENT=DRM_KMS_ZERO_COPY`.
2. `current/payload/home/nano-home.c`: zamienić `pixels[W*H]` na wskaźnik `pixels` (domyślnie `pixels_ram`), przed renderem przełączać `pixels = kms_prepare_backbuffer(W, H, 0)` i prezentować przez `kms_flip_direct()` (0× pełnego `memcpy`, bezpieczny fallback na `pixels_ram` + `/dev/fb0` przed `kms_close()`).
Weryfikacja:
- Host: `test-bento-reorg.py`, `test-bento-clock.py`, `test-music-bento.py`, `git diff --check`.
- PD10: `PRESENT=DRM_KMS_ZERO_COPY` w `sgx-summary.txt`, brak tearingu i niższe obciążenie CPU.
