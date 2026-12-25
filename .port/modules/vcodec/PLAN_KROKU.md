# Plan 1 kroku: vcodec (Etap 3c-skip — test ominięcia handshake BRZ/MDP przez IDCT_START=1 i IDCT_SKIP)
- Hipoteza: W `boot-6ac197e7/vcodec-probe.txt` `V1_SOI_DU` i `V2_SOI_RANGE` (`START=0, END=0`) nadal zatrzymały się na `STA=8ee11002` (`MCU=0`, `TMO=1`), podczas gdy `V4_OVF_IRQ` potwierdził DMA + IRQ SPI 16 (`INT=0x04`, `IRQS=1`, `TMO=0`). Powód: `START=0, END=0` oznacza dekodowanie wiersza 0 (inclusive), więc `JPG_CODEC` blokuje się na wyjściowym FIFO do nieuruchomionego `BRZ/MDP`.
- Zakres: `current/payload/module/pd10-vcodec-m4u.h`, `current/payload/module/pd10-vcodec-drv.c`, `.port/modules/vcodec/STATUS.md`.
- Zmiana: dodać `PD10_JPG_DEC_IDCT_SKIP1/2` (`0x8c/0x90`) i przetestować w `VCODEC_JPG_MTX` warianty `V2_SOI_ROW1` (`IDCT_START=1, END=1`) i `V3_SOI_SKIP` (`IDCT_SKIP1/2=0xffffffff`) obok `V1_SOI_DU` i `V4_OVF_IRQ`.
- Weryfikacja lokalna: `test-vcodec-policy.py`, `CC=cc`/`CC=clang test-vcodec-drv.py`, `git diff --check`.
- Weryfikacja na PD10: `vcodec-probe.txt` z `V2_SOI_ROW1` lub `V3_SOI_SKIP` `OK=1` (`INT=0x01`/`0x08`, `IRQS=1`, `TMO=0`).
