# Modul: watchdog
- Etap: patch opt-in `wdt-enable` wdrożony lokalnie (po potwierdzeniu restartów ~30 s na `b249-5e756eb`).
- Slowa kluczowe logow: watchdog,wdt,WDT_STATUS,PD10_WDT,pd10-mt6575-wdt
- Ostatni dzialajacy punkt: `boot-52b715ea` (`b243-b33a065`, `BIND_watchdog=BOUND:mtk-wdt`, `uptime=1725s`).
- Ostatni problem: `boot-0ebb48e2` (`uptime=23.97s`) i `boot-428c2533` (`uptime=7.54s`) na `b249-5e756eb` (`BOUND:pd10-mt6575-wdt`).
- Ostatnia zmiana: `current/payload/init` (`wdt_worker`) — domyślnie `WDT_STATUS=STANDBY` bez otwierania `/dev/watchdog0`; uzbrajanie tylko przy `/run/pd10/wdt-enable` z logowaniem `pings`, `last_rc`, `up` do `wdt-status.txt` i `/dev/pmsg0`.
- Oczekiwane na urzadzeniu: brak restartu po 30 s, `WDT_STATUS=STANDBY` w `wdt-status.txt` z `identity` i `bootstatus`.
- Nastepny krok: po weryfikacji stabilnego boota przeprowadzić ręczny test z `/run/pd10/wdt-enable` i w razie potrzeby dodać `max_hw_heartbeat_ms = 31000` w `pd10-watchdog.c`.
