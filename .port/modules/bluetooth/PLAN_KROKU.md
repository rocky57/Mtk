# Plan 1 kroku (bluetooth)
- Hipoteza: W `boot-5645b63c` (eMMC) warstwa sprzętowa i transportowa Bluetooth przez `pd10-wmt` + `hci_vhci` działa w pełni: `wmt-ready` ma `bluetooth=hci0`, `BT_HCI_REQUESTED=1`, `HCI_DEVICES=1`, `bt-probe.txt` raportuje `BT_IOCTL_DEV=hci0 bdaddr=5C:E2:F4:06:1C:63 acl_mtu=1021 cmd_tx=78 evt_rx=78 err_rx=0 err_tx=0` (zgodne ze stockowym adresem z `bluetooth/radio-camera.txt`). Jedynym brakiem jest `up=0` (`HCIDEVUP` -> `ENOSYS=38` przy braku demona userspace BlueZ/mgmt) oraz brak stosu BlueZ (`bluetoothd`/`bluetoothctl`) i UI parowania.
- Zakres:
  - Transport jądra (`hci0` + `pd10-wmt` + `wlan0`): zweryfikowany na PD10 (`boot-5645b63c`), bez dalszych zmian w `pd10-wmt.c`/`stp-runtime.h`.
  - Następny krok (osobny etap userspace): integracja pakietów `bluez` (`bluetoothd`, `bluetoothctl`) w rootfs + panel Bluetooth w `current/payload/home/` (skanowanie i parowanie).
- Weryfikacja: na PD10 po dodaniu BlueZ — `bluetoothctl power on` -> `scan on` -> parowanie przy aktywnym `wlan0`.
