# Modul: vcodec
- Etap: Etap 3c-skip **PASS** na PD10 (`boot-78a28c8e`: `MTX=1/1/1/1/1/1`, `V2_SOI_ROW1` i `V3_SOI_SKIP` `OK=1 INT=00000001 MCU=1 IRQS=1 TMO=0`); wdrożono lokalnie Etap 4/5 (ścieżka ioctl JPEG + `pd10-vcodec-ctl` w `init`).
- Slowa kluczowe logow: vcodec,VCODEC_DRV,VCODEC_MTX,VCODEC_JPG_MTX,T6_FHD_1080P_BUF,jpg_codec,larb0,irq
- Ostatni dzialajacy punkt: `boot-78a28c8e/vcodec-probe.txt` (`b246-b33a065`): `MTX=1/1/1/1/1/1`, `T4_JPEG_HW_DEC OK=1 INT=00000001 STA=98011000 MCU=1 IRQS=1 TMO=0`, `T6_FHD_1080P_BUF OK=1`.
- Ostatnia zmiana: `pd10-vcodec-drv.c` (`pd10_vcodec_jpeg_run_hw` ustawia `PD10_JPG_DEC_IDCT_SKIP1/2=0xffffffffU`) oraz `current/payload/init` (uruchomienie `pd10-vcodec-ctl info`/`jpeg-test`/`fhd-check` w `vcodec-probe.txt`, jeśli binarka obecna).
- Oczekiwane na urzadzeniu: `vcodec-probe.txt` z utrzymanym `MTX=1/1/1/1/1/1` oraz `JPEG_TEST rc=0 int=0x00000001` i `FHD_CHECK rc=0` (gdy `/bin/pd10-vcodec-ctl` jest w obrazie).
- Nastepny krok: przetestować na PD10; jeśli `VCODEC_CTL=ABSENT`, dodać pakowanie `pd10-vcodec-ctl` w `rebuild.sh`/`prepare.py` albo przejść do `BRZ/MDP` / `VDEC`.
