# Plan 1 kroku: wifi (usunięcie wyścigu w `nano-home` + diagnostyka i ponowienie `radio_worker`)
- Hipoteza: W `boot-5fae10a7` WMT przeszło poprawnie (`WMT READY`), a snapshot logu powstał w `33.96 s` (zanim `wlan0` wstaje w ~40 s). Gdy `nano-home` startuje przed `wlan0`: (1) `wifi-backend.h:200` kopiuje `old.message` (`"Wi-Fi interface not detected"`) do nowego stanu po starcie `wlan0`; (2) `nano-home.c:687` odświeża `W_STATUS` tylko co 30 s; (3) jeśli `radio_worker()` w `init` nie wykryje `wlan0` za 1. razem, kończy się bez ponowienia.
- Zakres: `current/payload/home/wifi-backend.h`, `current/payload/home/nano-home.c`, `current/payload/init`.
- Zmiana 1 (`wifi-backend.h:200`): nie kopiować `old.message`, gdy `old.state == W_NO_DEVICE || old.state == W_NO_SERVICE`.
- Zmiana 2 (`nano-home.c:687`): gdy `wifi_data.state == W_NO_DEVICE || wifi_data.state == W_NO_SERVICE`, odświeżać `W_STATUS` co `3 s` zamiast `30 s` (na ekranie Wi-Fi po pojawieniu się interfejsu automatycznie odpalić `W_SCAN`).
- Zmiana 3 (`init` `radio_worker`): przy braku `wlan0` zalogować stan `wlan_mt6620`, `/sys/class/net` i `ip link show wlan0` do `$LOG/radio-failure.txt` oraz ponowić próbę startu radia (1 retry).
- Weryfikacja lokalna: `sh -n current/payload/init`, testy `nano-home`.
- Weryfikacja na PD10: menu Wi-Fi samo znika z `Wi-Fi interface not detected` po pojawieniu się `wlan0` bez restartu.
