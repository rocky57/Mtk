# Modul: wifi
- Etap: Dodanie `interrupts = <0 42 8>;` dla `mmc@c1240000` w `unified.dts` (aktywacja `MMC_CAP_SDIO_IRQ`)
- Slowa kluczowe logow: wlan,sdio,c1240000,mt6620,cmd53,dma,sdio_max_hz,SDIO3 hardware IRQ
- Ostatni dzialajacy punkt: PD10 (`wlan0` stabilne, ~100 KiB/s przez brak `interrupts` w DTS i fallback na 10 ms polling `sdio_irq_thread`).
- Ostatnia zmiana: dodano `interrupts = <0 42 8>;` do `mmc@c1240000` w `current/payload/unified.dts`.
- Oczekiwane na urzadzeniu: wpis `PD10 SDIO3 hardware IRQ=... enabled` w `dmesg` i wzrost prędkości pobierania powyżej ~100 KiB/s.
- Nastepny krok: commit + push -> build CI -> test na PD10.
