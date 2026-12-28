# Modul: wifi
- Etap: Naprawa wyścigu `Wi-Fi interface not detected` w `nano-home` oraz diagnostyka + 1 retry `radio_worker` w `init`
- Slowa kluczowe logow: wlan,sdio,c1240000,mt6620,radio-failure,WLAN DIAG,Wi-Fi ready
- Ostatni dzialajacy punkt: PD10 (`WMT READY` przechodzi, `wlan0` rejestruje się w ~40 s).
- Ostatnia zmiana: `wifi-backend.h` nie kopiuje już starego komunikatu błędu po pojawieniu się `wlan0`; `nano-home.c` odpytuje `W_STATUS` co 3 s przy braku interfejsu i robi auto-`W_SCAN` na ekranie Wi-Fi; `init` loguje `wlan_mt6620`/`/sys/class/net`/`ip link show wlan0` i robi 1 retry `radio_worker`.
- Oczekiwane na urzadzeniu: menu Wi-Fi samo wykrywa `wlan0` bez restartu; przy błędzie radia `radio_worker` ponawia próbę i zapisuje diagnostykę w `radio-failure.txt`.
- Nastepny krok: commit + push -> build CI -> test na PD10.
