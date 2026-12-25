# Plan 1 kroku (watchdog)
- Hipoteza (potwierdzona logami SMB): Na `b249-5e756eb` (zawiera `1d5501f`) w `boot-0ebb48e2` (`uptime=23.97s`, `dmesg` do `22.25s`) i `boot-428c2533` (`uptime=7.54s`, `dmesg` do `22.25s`) sterownik `pd10-mt6575-wdt` zbindował `c0000000.watchdog` (`watchdog0`) o `t≈7.1s`, po czym `wdt_worker &` w `init:692` otworzył `/dev/watchdog0` (`timeout=30s`) i tablet zresetował się po ~30 s. Dla porównania: `boot-52b715ea` (`b243-b33a065`, `BIND_watchdog=BOUND:mtk-wdt`) działał ciągle `1725s` (28.7 min), a `boot-155ef220` (`b246-b33a065`) `818s` (13.6 min).
- Brak `wdt-status.txt` w `boot-0ebb48e2` i `boot-428c2533` (jak i `boot-timing.txt`) wynika z przerwania pracy przed kolejnym cyklem uploadu SMB (brak informacji o ewentualnym błędzie `printf '1' >&3`).
- Zakres: `current/payload/init` (`wdt_worker`, `unified_worker`), w kolejnym kroku `current/payload/module/pd10-watchdog.c` (`pd10_probe`).
- Zmiana (1 mały krok):
  1. W `current/payload/init`: domyślnie nie otwierać `/dev/watchdog0` — uzbrajać HW WDT wyłącznie przy jawnej fladze opt-in `/run/pd10/wdt-enable`; bez flagi zapisać `WDT_STATUS=STANDBY` z `identity` i `bootstatus`.
  2. W trybie `wdt-enable`: usunąć ciche `2>/dev/null || :` przy pingowaniu i zapisywać licznik/wynik/timestamp ostatniego pingu do `wdt-status.txt` oraz `/dev/pmsg0`.
  3. (Krok następczy po potwierdzeniu z logu) W `pd10-watchdog.c`: ustawić `wdd->max_hw_heartbeat_ms = 31000`.
- Weryfikacja (host): `sh -n current/payload/init`, `python3 current/payload/test.py`, `git diff --check`.
- Weryfikacja (PD10): brak restartu po 30 s na nowym buildzie; `WDT_STATUS=STANDBY` w `wdt-status.txt`. Po ręcznym teście z `wdt-enable`: widoczne kolejne pingi i brak resetu.
