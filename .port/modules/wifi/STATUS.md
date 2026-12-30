# Modul: wifi
- Etap: wdrożono krok `WIFI-IRQ-7` — przełączono `c1240000.mmc` na udowodnione sprzętowo **`SPI 45 LEVEL_LOW`** (`<0 45 8>`, z `pdiff=00000000/00002000/...`) i usunięto tymczasową sondę `of_iomap` GIC/sysirq.
- Slowa kluczowe logow: wlan,sdio,c1240000,mt6620,sdio_irq_stats,dma_hw_irqs,hw_irqs,poll_runs,nobody cared
- Ostatni dzialajacy punkt: `boot-2b3d49c8`: sonda `WIFI-IRQ-6` udowodniła bit 13 w banku 1 (`SPI 45`, aktywny poziom niski: `fddf7fff -> fddf5fff`).
- Ostatnia zmiana: `unified.dts` (`interrupts = <0 45 8>`), usunięto tymczasową sondę `GICD`/`sysirq` z `pd10-extra-mmc.c`.
- Oczekiwane na urzadzeniu: brak `nobody cared`, aktywne `MT_SYSIRQ 45 Level c1240000.mmc`, `hw_irqs > 0`, `dma_hw_irqs > 0`, `dma_irq_broken=0`, `poll_runs=0`, pełna prędkość Wi-Fi.
- Nastepny krok: po potwierdzeniu `hw_irqs > 0` na PD10 usunąć wątek fallback `pd10_sdio_poll_fn`.
