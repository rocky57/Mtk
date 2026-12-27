# Plan 1 kroku: wifi (dodanie `interrupts` dla `mmc@c1240000` w DTS, aby uruchomić `MMC_CAP_SDIO_IRQ`)
- Hipoteza: W `current/payload/unified.dts:22` węzeł `mmc@c1240000` nie ma właściwości `interrupts`, więc `platform_get_irq_optional(pdev, 0)` w `pd10-extra-mmc.c` zwraca `-ENXIO` i `MMC_CAP_SDIO_IRQ` nie jest włączane — jądro nadal używa 10 ms pollingu `sdio_irq_thread` (~100 KB/s).
- Zakres: `current/payload/unified.dts`.
- Zmiana (`unified.dts:22`): dodać `interrupts = <0 42 8>;` (MT6575 MSDC3 SPI 42, level-low) do `mmc@c1240000`.
- Weryfikacja lokalna: `python3 tools/pd10-quality.py` / `test.py`.
- Weryfikacja na PD10: wpis `PD10 SDIO3 hardware IRQ=... enabled` w `dmesg` oraz wyraźny wzrost prędkości pobierania powyżej ~100 KB/s.
