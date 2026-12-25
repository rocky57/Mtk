# Modul: vcodec
- Etap: Etap 4/5 prawie domknięty — `/bin/pd10-vcodec-ctl` działa w `boot-78835418` (`info` + `fhd-check` PASS), wdrożono fix `RANGE_EN=1` + `IDCT_START/END/NUM=0` w `pd10_vcodec_jpeg_run_hw` dla `jpeg-test`.
- Slowa kluczowe logow: vcodec,VCODEC_DRV,VCODEC_MTX,VCODEC_JPG_MTX,T6_FHD_1080P_BUF,JPEG_HW,FHD_CHECK
- Ostatni dzialajacy punkt: `boot-78835418/vcodec-probe.txt` (`b254-ef52446`): `MTX=1/1/1/1/1/1`, `VCODEC_DEV=PRESENT`, `ABI=1 CAPS=0x000003f3`, `FHD_CHECK rc=0`.
- Ostatnia zmiana: `pd10-vcodec-drv.c:329` — włączono `RANGE_EN=1` + `IDCT_START/END/NUM=0` przed `IDCT_SKIP1/2=0xffffffffU` (identycznie jak zweryfikowane `V3_SOI_SKIP`).
- Oczekiwane na urzadzeniu: `vcodec-probe.txt` -> `JPEG_HW rc=0 int=0x00000001 mcu=1` oraz utrzymane `MTX=1/1/1/1/1/1` i `FHD_CHECK rc=0`.
- Nastepny krok: zweryfikować `JPEG_HW rc=0` na PD10; potem podpięcie `BRZ/MDP` / dekodowanie okładek dla UI.
