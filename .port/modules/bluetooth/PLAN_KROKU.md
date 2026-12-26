# Plan 1 kroku (bluetooth)
- Hipoteza: W `boot-8c88e1f9` (Recovery `b270-f8b8cba`, 5164 KiB) `BT_HCI_REQUESTED=0`, `VHCI_DEV=missing`, `HCI_FOUND=0`, ponieważ `.github/workflows/build-recovery.yml:42` nadal ma domyślnie `PD10_BT_ENABLE=0` (tylko `build-pd10.yml` ma `1`). Dlatego poprawki z `b1b28d9`/`f8b8cba` (`service_loop()`, `txseq`, `pd10-wmt bt-probe`) nie zostały jeszcze przetestowane na PD10 z włączonym `VHCI`.
- Zakres:
  - `.github/workflows/build-recovery.yml`: ustawić domyślnie `bluetooth: default: true` i `PD10_BT_ENABLE: ${{ github.event_name == 'workflow_dispatch' && inputs.bluetooth == false && '0' || '1' }}` (identycznie jak `build-pd10.yml`; Recovery ma ~1 MiB zapasu poniżej limitu 6 291 456 B).
- Weryfikacja lokalna: `git diff --check`, sprawdzenie YAML w `.github/workflows/build-recovery.yml`.
- Weryfikacja na PD10 (1 boot Recovery/eMMC): `BT_HCI_REQUESTED=1`, `HCI_DEVICES=1`, `bluetooth=hci0` w `wmt-ready`, brak `Opcode 0x c03 failed: -110` oraz linia `BT_IOCTL_DEV=hci0 bdaddr=... up=1 running=1` w `bt-probe.txt` przy działającym `wlan0`.
