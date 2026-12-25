# Plan 1 kroku: vcodec (naprawa JPEG_HW rc=-1 errno=110 w /dev/pd10-vcodec)
- Hipoteza: W `boot-78835418/vcodec-probe.txt` (`b254-ef52446`) `/bin/pd10-vcodec-ctl` już jest w obrazie i działa (`info` -> `ABI=1 CAPS=0x000003f3`, `fhd-check` -> `rc=0`), ale `jpeg-test` daje `rc=-1 errno=110 int=0x00000000 sta=0x8ee11002` — identyczny stall FIFO jak `V1_SOI_DU`. Przyczyna: `pd10_vcodec_jpeg_run_hw` (`pd10-vcodec-drv.c:329`) ustawia `RANGE_EN=0`, przez co sprzęt MT6575 ignoruje `IDCT_SKIP1/2=0xffffffffU` i blokuje się na wyjściu do `BRZ/MDP`. W selftest `V3_SOI_SKIP` (`pd10-vcodec-drv.c:465-470`) przeszło `OK=1 INT=00000001 MCU=1` przy `RANGE_EN=1` + `IDCT_START=0` + `IDCT_END=0` + `IDCT_NUM=0`.
- Zakres: `current/payload/module/pd10-vcodec-drv.c` (`pd10_vcodec_jpeg_run_hw`).
- Zmiana (1 mały krok):
  1. W `pd10_vcodec_jpeg_run_hw:329`: ustawić `RANGE_EN=1U`, `IDCT_START=0U`, `IDCT_END=0U`, `IDCT_NUM=0U` przed `IDCT_SKIP1/2=0xffffffffU` (identycznie jak zweryfikowane `V3_SOI_SKIP`).
- Weryfikacja (host): `test-vcodec-policy.py`, `test-vcodec-drv.py`, `git diff --check`.
- Weryfikacja (PD10): `vcodec-probe.txt` -> `JPEG_HW rc=0 int=0x00000001 mcu=1` oraz utrzymane `MTX=1/1/1/1/1/1` i `FHD_CHECK rc=0`.
