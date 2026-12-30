# Modul: wifi
- Etap: wdrożono krok `WIFI-IRQ-8` — usunięto zbędny wątek pollingowy `pd10_sdio_poll_fn` po potwierdzeniu 100% sprzętowego `SPI 45 LEVEL_LOW` (`hw_irqs=3531`, `dma_hw_irqs=820`, `poll_runs=0`).
- Slowa kluczowe logow: wlan,sdio,c1240000,mt6620,sdio_irq_stats,dma_hw_irqs,hw_irqs,nobody cared
- Ostatni dzialajacy punkt: `boot-21b43976` (`b408-969dec0`): `27: 4333 MT_SYSIRQ 45 Level c1240000.mmc`, `hw_irqs=3531`, `dma_hw_irqs=820`, `dma_irq_broken=0`, `poll_runs=0`.
- Ostatnia zmiana: usunięto `pd10_sdio_poll_fn`, `sdio_poll_task`, `sdio_poll_runs`, `sdio_last_xfer`, `<linux/kthread.h>` i `<linux/hrtimer.h>` z `pd10-extra-mmc.c`.
- Oczekiwane na urzadzeniu: stabilne `wlan0` + DHCP + SMB wyłącznie na sprzętowym `SPI 45` bez wątku `pd10-sdio-poll`.
- Nastepny krok: po potwierdzeniu na PD10 zamknąć moduł `wifi` jako **DONE**.
