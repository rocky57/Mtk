# Plan kroku: wifi (WIFI-IRQ-8 — usunięcie zbędnego wątku pollingowego pd10_sdio_poll_fn po sukcesie SPI 45)
Hipoteza: w `boot-21b43976` (`b408-969dec0`) sprzętowe przerwanie `SPI 45 LEVEL_LOW` (`<0 45 8>`) działa w 100% bezbłędnie: `27: 4333 MT_SYSIRQ 45 Level c1240000.mmc`, `hw_irqs=3531`, `dma_hw_irqs=820`, `dma_irq_broken=0`, `poll_runs=0`, zero `nobody cared`. Wątek fallback `pd10_sdio_poll_fn` nie jest już potrzebny i stanowi czysty dług techniczny.
Audyt długu technicznego (Rule 3):
- Usunąć cały martwy kod pollingowy z `pd10-extra-mmc.c`: `pd10_sdio_poll_fn`, pola `sdio_poll_task`, `sdio_poll_runs`, `sdio_last_xfer`, budzenie `wake_up_process` w `pd10_enable_sdio_irq()`, tworzenie/zatrzymywanie kthreada w `pd10_probe()`/`pd10_remove()` oraz nieużywane nagłówki `<linux/kthread.h>` i `<linux/hrtimer.h>`.
Zmiany (1 minimalny krok porządkujący):
1. `current/payload/module/pd10-extra-mmc.c`: usunąć `pd10_sdio_poll_fn`, `sdio_poll_task`, `sdio_poll_runs`, `sdio_last_xfer`, `<linux/kthread.h>`, `<linux/hrtimer.h>`; w `sdio_irq_stats_show()` raportować czyste `irq`, `hw_irqs`, `dma_hw_irqs`, `dma_irq_broken`, `irq_en`, `int`, `inten`, `sdc_cfg`.
Weryfikacja:
- Host: `git diff --check`, `python3 current/payload/storage/test-msdc-protocol.py`.
- PD10: `hw_irqs > 0`, `dma_hw_irqs > 0`, `dma_irq_broken=0`, stabilne `wlan0` + DHCP + SMB bez wątku `pd10-sdio-poll` — po tym kroku zamykamy moduł `wifi` jako **DONE**.
