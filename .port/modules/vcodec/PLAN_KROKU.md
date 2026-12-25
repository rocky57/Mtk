# Plan 1 kroku: vcodec (Etap 4/5 — userspace /dev/pd10-vcodec po sukcesie MTX=1/1/1/1/1/1)
- Hipoteza: W `boot-78a28c8e/vcodec-probe.txt` (`b246-b33a065`) Etap 3c-skip **przeszedł w 100%** (`MTX=1/1/1/1/1/1`): zarówno `V2_SOI_ROW1`, jak i `V3_SOI_SKIP` dały `OK=1 INT=00000001 (EOF) STA=98011000 MCU=1 IRQS=1 TMO=0`. Ścieżka ioctl `PD10_VCODEC_IOCTL_JPEG_DEC` (`pd10_vcodec_jpeg_run_hw:329`) nadal jednak używa `RANGE_EN=0` bez `IDCT_SKIP`, więc wywołanie z userspace zablokuje się na FIFO `BRZ/MDP`, a `pd10-vcodec-ctl` nie jest jeszcze uruchamiany w `current/payload/init`.
- Zakres: `current/payload/module/pd10-vcodec-drv.c` (`pd10_vcodec_jpeg_run_hw`), `current/payload/init` (sekcja `vcodec-probe.txt`), `.port/modules/vcodec/STATUS.md`.
- Zmiana:
  1. W `pd10_vcodec_jpeg_run_hw`: ustawić sprawdzone `PD10_JPG_DEC_IDCT_SKIP1/2 = 0xffffffffU` (dla standalone decode bez `BRZ/MDP`), zachowując czysty reset po przerwaniu.
  2. W `current/payload/init` (w bloku `vcodec-probe.txt`, gdy istnieje `/dev/pd10-vcodec` i binarka `pd10-vcodec-ctl`): uruchomić `pd10-vcodec-ctl info`, `jpeg-test` i `fhd-check` z logowaniem do `vcodec-probe.txt`.
- Weryfikacja (host): `test-vcodec-policy.py`, `CC=cc`/`CC=clang test-vcodec-drv.py`, `git diff --check`.
- Weryfikacja (PD10): `vcodec-probe.txt` -> utrzymane `MTX=1/1/1/1/1/1` oraz `JPEG_TEST rc=0 int=0x00000001` i `FHD_CHECK rc=0` z `pd10-vcodec-ctl`.
