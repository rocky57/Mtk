# Modul: wifi
- Etap: wdrożono krok `WIFI-IRQ-3` — `SDIOIRQ = BIT(7)` (zamiast `BIT(1)`), czyszczenie `INTEN=0` i W1C `INT` przed `devm_request_irq()`, maskowanie `INT & INTEN` + obsługa stray bits w `pd10_sdio_irq()`, i czyste `interrupts = <0 42 4>;` w `unified.dts`.
- Slowa kluczowe logow: wlan,sdio,c1240000,mt6620,sdio_irq_stats,dma_hw_irqs,hw_irqs,poll_runs,nobody cared
- Ostatni dzialajacy punkt: `boot-5222b694`: potwierdzono że `SPI 42 Level-High` to aktywna linia `c1240000.mmc` (`100000` przerwań, `SPI 41 = 0`), a `int=00000080` (`BIT(7)`) to `SDIOIRQ`.
- Ostatnia zmiana: naprawiono bit `SDIOIRQ (BIT(7))` i pre-clear `INTEN`/`INT` w `pd10-extra-mmc.c`, usunięto martwe `SPI 41` z `unified.dts` i tymczasowy kod `irq2`/`irq2_hits`.
- Oczekiwane na urzadzeniu: brak `irq 28: nobody cared`, `hw_irqs > 0`, `dma_hw_irqs > 0`, `dma_irq_broken=0`, `poll_runs=0` i wyraźny skok prędkości Wi-Fi.
- Nastepny krok: po wgraniu obrazu zweryfikować `sdio_irq_stats` i `/proc/interrupts` w `unified.txt` oraz prędkość pobierania Wi-Fi.
