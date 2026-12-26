# Modul: bluetooth
- Etap: fix synchronizacji `txseq` STP + ioctl sonda `/bin/pd10-wmt bt-probe` wdrożone (przed buildem CI + testem na PD10)
- Slowa kluczowe logow: bt,bluetooth,hci,vhci,wmt,stp,6620,BT_IOCTL_DEV
- Ostatni dzialajacy punkt: PD10 (`boot-74ff4db9`): `BT_HCI_REQUESTED=1`, `HCI_DEVICES=1`, `BT hardware HCI Reset acknowledged`, `hci0` utworzone, `wlan0` działa równolegle.
- Ostatnia zmiana: natychmiastowa inkrementacja `l->txseq` po `f.ack == sent_seq` oraz przekazywanie ramek `f.type == BT` do `h4_receive(*vhci)` podczas sondy GPS w `stp-runtime.h`; subkomenda `pd10-wmt bt-probe` (`AF_BLUETOOTH`, `HCIGETDEVINFO`/`HCIDEVUP`) w `pd10-wmt.c` wywoływana z `bt_probe_snapshot()` w `init`.
- Oczekiwane na urzadzeniu: brak `Opcode 0x c03 failed: -110`, `bluetooth=hci0` w `wmt-ready`, a w `bt-probe.txt` linia `BT_IOCTL_DEV=hci0 bdaddr=... up=1 running=1` przy działającym `wlan0`.
- Nastepny krok: zielony build CI eMMC -> 1 boot na PD10 i weryfikacja `bt-probe.txt`.
