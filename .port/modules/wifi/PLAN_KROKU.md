# Plan 1 kroku: wifi (przyspieszenie RX powyżej ~100 KB/s przez SDIO IRQ / wyższy zegar)
- Hipoteza: `pd10-extra-mmc.c:870` nie ustawia `MMC_CAP_SDIO_IRQ`, więc jądro używa `sdio_irq_thread` (polling `CCCR_INTx` co 1 jiffy = 10 ms przy `CONFIG_HZ=100`), co ogranicza obsługę przerwań RX do 100/s (~100 KB/s); dodatkowo `init:612` ogranicza `sdio_max_hz=8000000` (zamiast 25 MHz).
- Zakres: `current/payload/module/pd10-extra-mmc.c`, `current/payload/init` (oraz `current/payload/emmc/init`).
- Zmiana 1 (`pd10-extra-mmc.c`): dodać obsługę sprzętowego `MMC_CAP_SDIO_IRQ` (`enable_sdio_irq` + obsługa przerwania `SDIOIRQ` z `platform_get_irq(pdev, 0)` zamiast 10 ms pollingu jądra).
- Zmiana 2 (`init` + `emmc/init`): podnieść `sdio_max_hz` z `8000000` na `25000000` (z zachowaniem fallbacku `pd10.sdio=slow` -> `1000000`).
- Weryfikacja lokalna: `python3 tools/pd10-quality.py` / `test-msdc-protocol.py`, `sh -n current/payload/init`.
- Weryfikacja na PD10: stabilne `wlan0` bez błędów CRC/timeout na `c1240000.mmc` i wyraźny wzrost prędkości pobierania (powyżej ~100 KB/s).
