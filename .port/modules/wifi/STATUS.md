# Modul: wifi
- Etap: Twardy power-cycle/re-bind MT6620 przy retry + poprawka dosyłania zaległych logów SMB i pełna whitelista diagnostyki radia/Wi-Fi
- Slowa kluczowe logow: wlan,sdio,c1240000,mt6620,RADIO retry,RADIO re-bound,radio-failure,wlan-events,SMB LOGS
- Ostatni dzialajacy punkt: PD10 (`WMT READY` -> `wlan0` w ~40 s; przy porażce WMT brakowało BT MAC i Wi-Fi, bo `radio_quiesce` odpinało `c1240000.mmc` bez `bind`).
- Ostatnia zmiana: dodano `radio_rebind()` i do 3 prób power-cycle MT6620 w `init`; wydzielono `smb_upload_logs_from()` w `smb-upload.h` i poprawiono `smb_upload_sd_backlog()` w `nano-net.c`; dodano `radio-worker/failure/load` i `wlan-worker/events/supplicant/first-failure` do whitelist SMB i SD (`usb-storage.sh`).
- Oczekiwane na urzadzeniu: po porażce 1. próby MT6620 sam robi re-bind/power-cycle bez restartu tabletu; zaległe `boot-*` i pełne logi radia/Wi-Fi trafiają na SMB.
- Nastepny krok: commit + push -> build CI -> test na PD10.
