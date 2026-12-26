# Plan 1 kroku (bluetooth)
- Hipoteza: W `boot-74ff4db9` `BT_HCI_REQUESTED=1`, `HCI_DEVICES=1`, `BT hardware HCI Reset acknowledged` i `device: 'hci0': device_add` (`t=30.61s`), ale jądro zgłasza `Bluetooth: hci0: Opcode 0x c03 failed: -110` (`t=32.66s`), bo `gps_probe_matrix()` uruchomiła się synchronicznie **przed** `service_loop()` i zablokowała obsługę `/dev/vhci` (i `wmt-ready` został na `bluetooth=hci-pending`).
- Zakres:
  - `current/payload/radio/pd10-wmt.c`: **usunąć** wywołanie `gps_probe_matrix()` sprzed `service_loop()` (sonda GPS musi być wyzwalana wyłącznie po rejestracji `hci0` i nie może blokować `/dev/vhci` ani `WMT_READY`).
  - `current/payload/init` (`bt_probe_snapshot`): dodać krótkie oczekiwanie (do 5 s) na `bluetooth=hci*` w `wmt-ready` i opcjonalny `hciconfig`/`hcitool` (z `wlan0` działającym równolegle).
- Zmiana: 1 mały krok odblokowujący `service_loop()` natychmiast po `create_vhci()`/`publish_ready()`.
- Weryfikacja lokalna: `python3 current/payload/radio/test-wmt.py`, `sh -n current/payload/init`, `git diff --check`.
- Weryfikacja na PD10 (1 boot): brak `Opcode 0x c03 failed: -110` w `kernel-boot.log`, `bluetooth=hci0` w `wmt-ready`, oraz aktywne `hci0` równolegle z `wlan0`.
