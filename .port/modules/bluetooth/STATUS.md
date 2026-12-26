# Modul: bluetooth
- Etap: fix kolejności `service_loop()` wdrożony (przed buildem CI + testem na PD10)
- Slowa kluczowe logow: bt,bluetooth,hci,vhci,wmt,stp,6620
- Ostatni dzialajacy punkt: PD10 (`boot-74ff4db9`): `BT_HCI_REQUESTED=1`, `HCI_DEVICES=1`, `BT hardware HCI Reset acknowledged`, `hci0` utworzone (`t=30.61s`), `wlan0` działa równolegle; jedyny błąd to `Opcode 0x c03 failed: -110` (`t=32.66s`) przez synchroniczny `gps_probe_matrix()` przed `service_loop()`.
- Ostatnia zmiana: usunięto `gps_probe_matrix()` sprzed `service_loop()` w `pd10-wmt.c` (przeniesiona do opóźnionego startu w `service_loop()` za `hci0`), dodano oczekiwanie do 5 s na `bluetooth=hci*` w `bt_probe_snapshot()` (`init`).
- Oczekiwane na urzadzeniu: brak `Opcode 0x c03 failed: -110`, `bluetooth=hci0` w `wmt-ready` i aktywne `hci0` równolegle z `wlan0`.
- Nastepny krok: commit + push -> build CI eMMC -> 1 boot na PD10.
