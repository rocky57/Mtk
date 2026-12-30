# Plan kroku: wifi (WIFI-IRQ-7 — przełączenie MSDC3 na udowodnione sprzętowo SPI 45 LEVEL_LOW + sprzątanie sondy GIC)
Hipoteza: sonda `WIFI-IRQ-6` w `boot-2b3d49c8` dała 100% krzemowy dowód: przełączenie `MSDC3 INTEN 0 -> 0x80` zmieniło dokładnie 1 bit z 128 w `GICD_ISPENDR`: `p0_1=fddf7fff -> p1_1=fddf5fff`, `pdiff=00000000/00002000/00000000/00000000`. Bit 13 w banku 1 (`SPI 32..63`) to **`SPI 45` (`GIC 77`)**, a przejście `1 -> 0` przy `pol[1][13]=0` dowodzi polaryzacji **`IRQ_TYPE_LEVEL_LOW` (`8`)**!
Audyt długu technicznego (Rule 3):
- Usunąć tymczasowy odczyt `of_iomap` (GIC + sysirq) i `#include <linux/of_address.h>` z `pd10-extra-mmc.c`.
- Wątek `pd10_sdio_poll_fn` zostawić jeszcze na ten 1 boot weryfikacyjny (usypia się trwale po 1. HW IRQ), a usunąć w następnym kroku po potwierdzeniu `hw_irqs > 0`, `dma_hw_irqs > 0`, `poll_runs = 0`.
Zmiany (1 minimalny krok naprawczy):
1. `current/payload/unified.dts`: na `mmc@c1240000` zmienić `interrupts = <0 47 8>;` na `interrupts = <0 45 8>;` (udowodnione sprzętowo `SPI 45`, `IRQ_TYPE_LEVEL_LOW`).
2. `current/payload/module/pd10-extra-mmc.c`: usunąć tymczasowe `of_iomap` z `sdio_irq_stats_show()` i `#include <linux/of_address.h>`.
Weryfikacja:
- Host: `git diff --check`, `python3 current/payload/storage/test-msdc-protocol.py`.
- PD10: brak `nobody cared`, aktywne `MT_SYSIRQ 45 Level c1240000.mmc` w `/proc/interrupts`, w `sdio_irq_stats`: `hw_irqs > 0`, `dma_hw_irqs > 0`, `dma_irq_broken=0`, `poll_runs=0` i skok prędkości Wi-Fi.
