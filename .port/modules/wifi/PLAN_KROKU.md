# Plan kroku: wifi (WIFI-IRQ-2 — sonda SPI 41 vs SPI 42 level-high dla `c1240000.mmc` w 1 boocie)
Cel: znaleźć prawdziwy numer/polaryzację GIC SPI dla `c1240000.mmc` (MSDC3/SDIO), uruchomić sprzętowe przerwania `DMA XFER` i `SDIO DAT1 IRQ` i znieść polling Wi-Fi.
Dowód z `boot-a62511bf` (`unified.txt`):
- `irq=27 hw_irqs=0 dma_hw_irqs=0 dma_irq_broken=1 poll_runs=3262`, `27: 0 MT_SYSIRQ 42 Level c1240000.mmc`.
- Nawet zwykłe przerwanie `DMA XFER` (`BIT(12)`) ani razu nie wybudziło `MT_SYSIRQ 42` z polaryzacją `8` (`IRQ_TYPE_LEVEL_LOW`) — czyli `c1240000.mmc` wisi albo na **SPI 41** (`MSDC2`/`3` zamienione w MT6575), albo na **SPI 42 z polaryzacją `4` (`IRQ_TYPE_LEVEL_HIGH`)** (jak `SPI 79` w `vcodec`).
Audyt długu technicznego (Rule 3):
- Bez działającego sprzętowego IRQ na `c1240000.mmc` Wi-Fi nie pozbędzie się wątku `pd10_sdio_poll_fn` ani pollingu `pd10_poll_fast()` (przy `.hres_active: 0` ogranicza to transfer do ~300 KB/s).
Zmiany (1 boot, macierz 2 kandydatów z bezpiecznym fallbackiem):
1. `current/payload/unified.dts`: ustawić na `mmc@c1240000` dwa wpisy `interrupts = <0 41 8>, <0 42 4>;`.
2. `current/payload/module/pd10-extra-mmc.c`: zarejestrować oba IRQ (`irq` + `irq2`) na tym samym handlerze `pd10_sdio_irq` z osobnymi licznikami `irq1_hits`/`irq2_hits` wypisywanymi w `sdio_irq_stats` (oraz w `init` rozszerzyć `grep /proc/interrupts`). Gdy którykolwiek wybudzi `dma_done`, `dma_irq_broken` zostaje `0` i DMA + DAT1 działają sprzętowo.
Weryfikacja:
- Host: `test-storage.py`, `test-msdc-protocol.py`, `test-sgx-policy.py`, `git diff --check`.
- PD10: `irq1_hits > 0` (SPI 41) albo `irq2_hits > 0` (SPI 42 level-high) w `unified.txt` + `dma_hw_irqs > 0` + skok transferu Wi-Fi.
