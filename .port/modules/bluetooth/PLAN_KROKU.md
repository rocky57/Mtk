# Plan 1 kroku (bluetooth)
- Hipoteza: W `boot-78835418` MT6620 (`hw=8a11`, patch E3) i pełny STP działają, ale `BT_HCI_REQUESTED=0` i `HCI_DEVICES=0`, bo `.github/workflows/build-pd10.yml` ustawia `PD10_BT_ENABLE=0` (brak `CONFIG_BT_HCIVHCI`, `/dev/vhci` i `yecon,bt-hci`). Dodatkowo `start_bt()` w `pd10-wmt.c` używa fatalnego `exchange()` (timeout/fragmentacja zabiłyby `wlan0`), a SMB nie wysyła `wmt-ready` ani telemetrii `hci0`.
- Zakres:
  - `.github/workflows/build-pd10.yml`: domyślne `PD10_BT_ENABLE: '1'` dla obrazu eMMC (Recovery bez zmian — limit 6 MiB).
  - `current/payload/radio/pd10-wmt.c` (`start_bt`, `exchange`): bezpieczny odbiór `WMT FUNC_CTRL(0,1)` + `HCI Reset` z reasemblacją H4 i fallbackiem `bt_status="unavailable"` bez `exit(1)` (zachowanie `wlan0`).
  - `current/payload/init` + `current/payload/nanonet/smb-upload.h`: zapis `/run/pd10/bt-probe.txt` (`wmt-ready`, `/sys/class/bluetooth/hci0/*`, raw HCI `Read Local Version` + `Read BD_ADDR` + krótki Inquiry) i dodanie `wmt-ready`, `bt-probe.txt` do listy SMB.
- Weryfikacja lokalna: `python3 current/payload/radio/test-wmt.py`, `python3 current/payload/radio/test-stp-runtime.py`, `python3 current/payload/network/test-kconfig.py`, `python3 tools/pd10-quality.py`.
- Weryfikacja na PD10 (1 boot): `driver-status.txt` pokazuje `BT_HCI_REQUESTED=1`, `HCI_DEVICES=1`; `wmt-ready` ma `bluetooth=hci0`; `bt-probe.txt` zwraca rzeczywistą wersję HCI i BD_ADDR przy równoległym działaniu `wlan0`.
