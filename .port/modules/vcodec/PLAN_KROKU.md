# Plan 1 kroku: vcodec (Etap 3c-mtx — 1-bootowa macierz diagnostyczna `T4_JPEG_HW_DEC` dla `STA=8ee11002`)
- Hipoteza: W `boot-48520e0c/vcodec-probe.txt` **4 z 5 testów `pd10-vcodec-drv.ko` przeszły (`MTX=1/1/1/0/1`, `VCODEC_DRV=5`, `VCODEC_DEV=PRESENT`)**. Tylko `T4_JPEG_HW_DEC` zakończył się timeoutem (`INT=00000000 STA=8ee11002 MCU=0 BRP=fffffffc IRQS=0 TBL_NZ=0 TMO=1`). Nie wiadomo jeszcze, czy przyczyną jest: (a) wektor `FILE_ADDR` wskazujący na `SOI` (`0xFFD8`) zamiast na dane skompresowane po nagłówku `SOS` (`0xFFDA`), (b) brak ustawienia `REG_JPEG_DEC_FILE_BRP` (`+0x48`), (c) niepoprawny odczyt zwrotny rejestrów/resetu `JPG_CODEC`, czy (d) brak załączonego `INT_STA` po stronie sprzętu (niezależnie od IRQ SPI 16).
- Zakres: `current/payload/module/pd10-vcodec-drv.c`, `.port/modules/vcodec/STATUS.md`.
- Zmiana (niezależna 1-bootowa macierz `VCODEC_JPG_MTX`, każdy wariant robi `pd10_jpg_dec_hw_reset()` przed startem i nie przerywa pozostałych):
  1. `V1_FULL_SOI` — `FILE_ADDR=src_dma` (od `FF D8`) + pełny readback (`FILE_RB`, `TBL_RB`, `CTRL_RB`, `INT`, `STA`, `MCU`, `BRP`, `IRQS`, `TBL_NZ`).
  2. `V2_SOS_DATA` — `FILE_ADDR=src_dma+sos_off` (dane po nagłówku `FF DA`).
  3. `V3_BRP_END` — jak `V1`, plus jawny zapis `FILE_BRP=(src_dma+fsz_reg)&~3U`.
  4. `V4_SOS_BRP` — jak `V2` + jawny `FILE_BRP`.
  5. `V5_POLL_RAW` — pasywny odczyt `INT_STA`/`STATUS` bez polegania na IRQ (rozróżnia błąd IRQ SPI 16 od braku startu HW) + stan `LARB0_STAT`.
- Weryfikacja lokalna: `python3 current/payload/module/test-vcodec-policy.py`, `CC=cc` + `CC=clang python3 current/payload/module/test-vcodec-drv.py`, `git diff --check`.
- Weryfikacja na PD10: `vcodec-probe.txt` z 5 liniami `VCODEC_JPG_MTX NAME=V1..V5`.
