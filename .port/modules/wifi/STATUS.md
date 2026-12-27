# Modul: wifi
- Etap: Usunięcie niedziałającego DAT1 IRQ i wdrożenie adaptacyjnego fast-poll SDIO (`pd10-sdio-poll`)
- Slowa kluczowe logow: wlan,sdio,c1240000,mt6620,adaptive fast-poll,OID Timeout
- Ostatni dzialajacy punkt: PD10 (`wlan0` z pollingiem ~100 KiB/s; sprzętowe DAT1 IRQ nie działało bo stock `msdc3_hw flags=0x1090` używa EINT).
- Ostatnia zmiana: usunięto `interrupts = <0 42 8>;` z `unified.dts` i zastąpiono `devm_request_irq` w `pd10-extra-mmc.c` wątkiem `pd10-sdio-poll` (100 us przy aktywnym CMD53, 10 ms w bezczynności).
- Oczekiwane na urzadzeniu: stabilne połączenie `wlan0` (brak `OID Timeout`), działające logi SMB i prędkość pobierania wyraźnie >100 KiB/s.
- Nastepny krok: commit + push -> build CI -> test na PD10.
