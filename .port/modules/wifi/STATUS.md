# Modul: wifi
- Etap: Przyspieszenie Wi-Fi SDIO3 (sprzętowe `MMC_CAP_SDIO_IRQ` + `sdio_max_hz=25000000`)
- Slowa kluczowe logow: wlan,sdio,c1240000,mt6620,cmd53,dma,sdio_max_hz,SDIO3 hardware IRQ
- Ostatni dzialajacy punkt: PD10 (`wlan0` stabilne, ale ~100 KiB/s przez 10 ms polling `sdio_irq_thread` i `8 MHz` SDIO).
- Ostatnia zmiana: dodano `pd10_enable_sdio_irq` / `pd10_sdio_irq` (`MMC_CAP_SDIO_IRQ`) w `pd10-extra-mmc.c` oraz podniesiono `sdio_cap` do `25000000` w `init` i `emmc/init`.
- Oczekiwane na urzadzeniu: stabilne `wlan0` (zero CRC/timeout na `c1240000.mmc`), wpis `PD10 SDIO3 hardware IRQ=... enabled` i wyraźnie szybsze pobieranie (>100 KiB/s).
- Nastepny krok: commit + push -> build CI -> test na PD10.
