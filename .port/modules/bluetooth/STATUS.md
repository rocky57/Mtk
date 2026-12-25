# Modul: bluetooth
- Etap: patch wdrożony (przed buildem CI + testem na PD10)
- Slowa kluczowe logow: bt,bluetooth,hci,vhci,wmt,stp,6620
- Ostatni dzialajacy punkt: PD10 (`boot-78835418`): MT6620 WMT/STP dziala (`hw=8a11`, patch E3, `wlan0` live), ale `BT_HCI_REQUESTED=0`, `HCI_DEVICES=0`.
- Ostatnia zmiana: domyślne `PD10_BT_ENABLE=1` w `.github/workflows/build-pd10.yml` (eMMC); nie-fatalny `start_bt()` z `soft_exchange()` i reasemblacją H4 `soft_bt_hci_reset()` w `pd10-wmt.c` / `stp-runtime.h`; `bt_probe_snapshot()` w `init` oraz eksport `wmt-ready` i `bt-probe.txt` w `smb-upload.h` i USB CDC.
- Oczekiwane na urzadzeniu: `BT_HCI_REQUESTED=1`, `HCI_DEVICES=1`, `bluetooth=hci0` w `wmt-ready`, realna wersja HCI i BD_ADDR w `bt-probe.txt` bez regresji `wlan0`.
- Nastepny krok: commit + push -> build CI eMMC -> 1 boot na PD10 i odczyt `bt-probe.txt` + `driver-status.txt`.
