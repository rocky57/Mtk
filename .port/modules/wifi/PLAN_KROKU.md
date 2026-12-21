# Plan 1 kroku: wifi (usunięcie 30–50 ms kar jiffy na pakiet SDIO + podniesienie `sdio_max_hz` z 1 MHz do 8 MHz)
- Hipoteza: W `boot-419485f3/kernel-boot.log` każda pojedyncza 4-bajtowa operacja SDIO HIF trwa ~20 ms, a każdy pakiet DMA Wi-Fi śpi 3×10 ms w `dma_transfer()` (`pd10-extra-mmc.c:353,356,371` — `readl_poll_timeout` przy `CONFIG_HZ=100` bez hrtimers) oraz w `pio_transfer()` (`:337` — `usleep_range(30,60)` dla `h->sdio`); dodatkowo `init:446` ładuje `pd10-extra-mmc.ko` bez `sdio_max_hz`, zostawiając Wi-Fi na `1 MHz`. Razem dławi to transfer TCP do ~35 KiB/s (~2.5–3 min za 6 MiB).
- Zakres: `current/payload/module/pd10-extra-mmc.c`, `current/payload/init`, `current/payload/emmc/init`, `current/payload/nanonet/ota-github.h`.
- Zmiana 1 (`pd10-extra-mmc.c`): przełączyć 3 pętle `readl_poll_timeout` w `dma_transfer()` (`INT`, `DMA_CFG`, `STS`) na `pd10_poll_fast()` oraz użyć `udelay(2); cond_resched();` także dla krótkich transferów `h->sdio` w `pio_transfer():337`.
- Zmiana 2 (`init` + `emmc/init`): przekazać bezpieczne `sdio_max_hz=8000000` (8 MHz, 8× szybciej niż 1 MHz, z bezpiecznym powrotem `pd10.sdio=slow` -> `1000000`).
- Zmiana 3 (`ota-github.h`): dodać raportowanie postępu w KiB także podczas pobierania `recovery.img` (`OTA RECOVERY DOWNLOADING: X/Y KiB`).
- Weryfikacja lokalna: `test-msdc-protocol.py`, `test-storage.py`, `test-ota-github.py` (`cc` + `clang`), `sh -n current/payload/init`, `git diff --check`.
- Weryfikacja na PD10: stabilne `wlan0` (zero błędów CRC/timeout na `c1240000.mmc`) i pobieranie 5–6 MiB z GitHuba w ~10–20 s zamiast ~2–3 min.
