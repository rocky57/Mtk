# Modul: wifi
- Etap: Przyspieszenie Wi-Fi SDIO3 (`pd10_poll_fast()` w `dma_transfer()`/`pio_transfer()` + `sdio_max_hz=8000000`) i pasek postępu `OTA RECOVERY DOWNLOADING` (przed testem CI + PD10)
- Slowa kluczowe logow: wlan,sdio,c1240000,mt6620,cmd53,dma,sdio_max_hz
- Ostatni dzialajacy punkt: PD10 (`boot-419485f3`): `wlan0` działało stabilnie, ale z prędkością ~35 KiB/s przez `1 MHz` SDIO i 30–50 ms kar jiffy na pakiet.
- Ostatnia zmiana: przełączono `dma_transfer()` i `pio_transfer()` (`h->sdio`) w `pd10-extra-mmc.c` na szybki busy-poll, dodano `sdio_max_hz=8000000` (z fallbackiem `pd10.sdio=slow`) w `init` i `emmc/init` oraz raportowanie `OTA RECOVERY DOWNLOADING: X/Y KiB` w `ota-github.h`.
- Oczekiwane na urzadzeniu: stabilne `wlan0` (zero CRC/timeout na `c1240000.mmc`) i pobieranie 5–6 MiB z GitHuba w ~10–20 s z widocznym postępem KiB.
- Nastepny krok: commit + push -> build CI -> test na PD10 (sprawdzenie czasu pobierania OTA oraz logów `c1240000.mmc`).
