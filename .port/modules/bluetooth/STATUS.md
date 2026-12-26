# Modul: bluetooth
- Etap: transport jądra (`hci0` przez `pd10-wmt` + `hci_vhci`) zweryfikowany na PD10 (`boot-5645b63c`); gotowe do integracji userspace BlueZ + UI
- Slowa kluczowe logow: bt,bluetooth,hci,vhci,wmt,stp,6620,BT_IOCTL_DEV
- Ostatni dzialajacy punkt: PD10 (`boot-5645b63c`): `BT_HCI_REQUESTED=1`, `HCI_DEVICES=1`, `bluetooth=hci0` w `wmt-ready`, `bt-probe.txt` -> `BT_IOCTL_DEV=hci0 bdaddr=5C:E2:F4:06:1C:63 acl_mtu=1021 cmd_tx=78 evt_rx=78 err_rx=0 err_tx=0` równolegle z `wlan0`.
- Ostatnia zmiana: brak zmian w kodzie transportu/jądra (etap transportowy zamknięty).
- Oczekiwane na urzadzeniu: po dodaniu `bluez` (`bluetoothd`, `bluetoothctl`) i panelu UI — `bluetoothctl power on`, skanowanie i parowanie przy działającym `wlan0`.
- Nastepny krok: integracja pakietów `bluez` w rootfs oraz panelu Bluetooth w `current/payload/home/` (np. przez `/pd10-ui-feature`).
