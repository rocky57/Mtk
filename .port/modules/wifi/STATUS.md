# Modul: wifi
- Etap: wdrożono krok `WIFI-IRQ-1` — sprzętowe przerwanie zakończenia DMA `XFER|DATTO|DATCRC` na `IRQ 27` (`SPI 42`) z `completion` i licznikiem `dma_hw_irqs` w `pd10-extra-mmc.c`.
- Slowa kluczowe logow: wlan,sdio,c1240000,mt6620,sdio_irq_stats,dma_hw_irqs,hw_irqs,poll_runs
- Ostatni dzialajacy punkt: `boot-1b661e37`: Wi-Fi ~300 KB/s (`HZ_250`), `irq=27 hw_irqs=0 poll_runs=2856 inten=00000002 sdc_cfg=ff190000`, `.hres_active: 0`.
- Ostatnia zmiana: obsłużono `XFER|DATTO|DATCRC` w `pd10_sdio_irq` + `wait_for_completion_timeout(&h->dma_done, 20 ms)` w `dma_transfer()` (z automatycznym fallbackiem `dma_irq_broken=true` na `pd10_poll_fast` o progu `500 µs`) oraz dopisano `dma_hw_irqs`/`dma_irq_broken` do `sdio_irq_stats`.
- Oczekiwane na urzadzeniu: `dma_hw_irqs > 0` (dowód fizycznego działania `SPI 42`) i przyspieszenie transferu Wi-Fi powyżej 600 KB/s–1 MB/s.
- Nastepny krok: po wgraniu obrazu odczytać `=== sdio irq & timer ===` z `unified.txt` i prędkość pobierania OTA.
