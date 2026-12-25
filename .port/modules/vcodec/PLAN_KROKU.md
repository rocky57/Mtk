# Plan 1 kroku: vcodec (Etap 3c-sos — przełączenie `pd10_vcodec_jpeg_run_hw()` na offset `SOS`)
- Hipoteza: `boot-b913cb8d/vcodec-probe.txt` potwierdził, że `V2_SOS_DATA` wyzwala IRQ SPI 16 natychmiast (`IRQS=1, TMO=0, INT=00000004`), podczas gdy start od `SOI` zawiesza się na `STA=8ee11002`.
- Zakres: `current/payload/module/pd10-vcodec-drv.c`, `.port/modules/vcodec/STATUS.md`.
- Zmiana: użyć `pd10_jpeg_find_sos_data()` w `pd10_vcodec_jpeg_run_hw()` dla `FILE_ADDR` i `FILE_SIZE`.
- Weryfikacja lokalna: `test-vcodec-policy.py`, `test-vcodec-drv.py`, `git diff --check`.
- Weryfikacja na PD10: `PD10_VCODEC_IOCTL_JPEG_DEC` bez timeoutu (`TMO=0`, `IRQS=1`).
