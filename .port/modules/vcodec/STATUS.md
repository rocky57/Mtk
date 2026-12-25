# Modul: vcodec
- Etap: Etap 3c-skip **PASS** na PD10 (`boot-428c2533`, `b249-5e756eb`: `MTX=1/1/1/1/1/1`, `VCODEC_DEV=PRESENT`, `VCODEC_CTL=ABSENT`); wdrożono lokalnie budowanie i pakowanie `/bin/pd10-vcodec-ctl`.
- Slowa kluczowe logow: vcodec,VCODEC_DRV,VCODEC_MTX,VCODEC_JPG_MTX,T6_FHD_1080P_BUF,jpg_codec,larb0,irq
- Ostatni dzialajacy punkt: `boot-428c2533/vcodec-probe.txt` (`b249-5e756eb`): `MTX=1/1/1/1/1/1`, `T4_JPEG_HW_DEC OK=1 INT=00000001 STA=98011000 MCU=1 IRQS=1 TMO=0`, `T6_FHD_1080P_BUF OK=1`, `VCODEC_DEV=PRESENT`.
- Ostatnia zmiana: `current/payload/rebuild.sh` (statyczna kompilacja ARMv7 `pd10-vcodec-ctl`) i `current/payload/prepare.py` (pakowanie `/bin/pd10-vcodec-ctl` do ramdisku recovery, gdy plik istnieje).
- Oczekiwane na urzadzeniu: `vcodec-probe.txt` bez `VCODEC_CTL=ABSENT`, z wynikami `pd10-vcodec-ctl info`, `jpeg-test` (`rc=0 int=0x00000001`) i `fhd-check` (`rc=0`).
- Nastepny krok: przebudować (sprawdzić limit 6 MiB dla `RECOVERY`) i przetestować na PD10.
