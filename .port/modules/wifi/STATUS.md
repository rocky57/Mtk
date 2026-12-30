# Modul: wifi
- Etap: wdrożono krok `WIFI-IRQ-5` — sonda tylko-do-odczytu `GICD_ISPENDR`/`INT_POL_CTL` w `sdio_irq_stats_show()` oraz czysta maska `INT` dla eMMC w `pd10-extra-mmc.c`.
- Slowa kluczowe logow: wlan,sdio,c1240000,mt6620,sdio_irq_stats,dma_hw_irqs,hw_irqs,poll_runs,nobody cared
- Ostatni dzialajacy punkt: `boot-a83d73d2`: `SPI 47 LEVEL_LOW` (`<0 47 8>`) wyeliminował `nobody cared`, ale `hw_irqs=0` przy `int=00000080 inten=00000080`.
- Ostatnia zmiana: dodano odczyt `pol[0..3]`, `gic_en[0..3]`, `pdiff[0..3]` w `sdio_irq_stats_show()` i zachowano `~SDIOIRQ` wyłącznie dla `h->sdio`.
- Oczekiwane na urzadzeniu: `pdiff` w `sdio_irq_stats` wskaże dokładny bit `GICD` reagujący na `MSDC3 INTEN` (lub brak propagacji z `MSDC3`).
- Nastepny krok: odczytać `sdio_irq_stats` z `unified.txt` po wgraniu obrazu.
