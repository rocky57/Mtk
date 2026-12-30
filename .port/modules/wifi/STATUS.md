# Modul: wifi
- Etap: wdrożono krok `WIFI-IRQ-4` — fabryczny `SPI 47 LEVEL_LOW` (`<0 47 8>`, GIC 79 z `idle/proc_interrupts.txt`), zamiana pozostałych `&~BIT(1)` na `&~SDIOIRQ` oraz odtwarzanie `SDIOIRQ` w `INTEN` po `recover_host()`.
- Slowa kluczowe logow: wlan,sdio,c1240000,mt6620,sdio_irq_stats,dma_hw_irqs,hw_irqs,poll_runs,nobody cared
- Ostatni dzialajacy punkt: `boot-74ea6565`: `SPI 42` dał `irq 27: nobody cared`, a `idle/proc_interrupts.txt` potwierdził `79 = mtk-sd (MSDC3)` = `SPI 47` `LEVEL_LOW`.
- Ostatnia zmiana: `unified.dts` (`interrupts = <0 47 8>`), `pd10-extra-mmc.c` (`&~SDIOIRQ` w `reset_host`/`recover_host`/`exec_cmd` + restore `INTEN` w `recover_host`).
- Oczekiwane na urzadzeniu: zero `nobody cared`, `MT_SYSIRQ 47 Level c1240000.mmc` w `/proc/interrupts`, `hw_irqs > 0`, `dma_hw_irqs > 0`, `dma_irq_broken=0`, `poll_runs=0`, skok prędkości Wi-Fi.
- Nastepny krok: po potwierdzeniu `hw_irqs > 0` na PD10 usunąć wątek fallback `pd10_sdio_poll_fn`.
