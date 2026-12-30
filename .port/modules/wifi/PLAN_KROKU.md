# Plan kroku: wifi (WIFI-IRQ-3 — naprawić SDIOIRQ=BIT(7), wyczyścić INT/INTEN przed request_irq i zostawić tylko SPI 42 Level-High)
Hipoteza: w `boot-5222b694` `SPI 42` (`IRQ_TYPE_LEVEL_HIGH = 4`) wystrzelił `100000` razy (`irq 28: nobody cared` już w `2.527s` w `pd10_probe`, zanim ruszył WMT/Wi-Fi), podczas gdy `SPI 41` miał `0` trafień. Znalazły się 2 bugi: (1) `pd10_enable_sdio_irq()`/`pd10_sdio_irq()` używały `BIT(1)` (`CDSC`) zamiast `BIT(7)` (`0x80` = `SDIOIRQ`, dokładnie widoczne jako `int=00000080` w `unified.txt`), (2) przed `devm_request_irq()` nie wyzerowano `INTEN` i W1C `INT`, przez co zaległe przerwanie wywołało burzę `IRQ_NONE` i wyłączyło IRQ 28 na stałe.
Audyt długu technicznego (Rule 3):
- Usuwamy tymczasową sondę `irq2`/`irq2_hits` oraz martwe `SPI 41` z DTS; `pd10_sdio_poll_fn` uśpi się automatycznie po pierwszym `sdio_hw_irqs > 0`.
Zmiany (1 czysty krok naprawczy):
1. `current/payload/unified.dts`: na `mmc@c1240000` zostawić wyłącznie `interrupts = <0 42 4>;`.
2. `current/payload/module/pd10-extra-mmc.c`:
   - dodać `#define SDIOIRQ BIT(7)` i zastąpić `BIT(1)` przez `SDIOIRQ` w `pd10_enable_sdio_irq()` oraz `pd10_sdio_irq()`;
   - w `pd10_probe()` przed `devm_request_irq()` wyzerować `wr(h, INTEN, 0); wr(h, INT, rd(h, INT));`;
   - w `pd10_sdio_irq()` maskować `st = rd(h, INT) & rd(h, INTEN)`, a nieoczekiwane bity w `st` wyczyścić W1C i zwrócić `IRQ_HANDLED` (zero `nobody cared`); usunąć `irq2`/`irq2_hits`.
Weryfikacja:
- Host: `test-storage.py`, `test-msdc-protocol.py`, `test-sgx-policy.py`, `git diff --check`.
- PD10: brak `irq 28: nobody cared`, `hw_irqs > 0`, `dma_hw_irqs > 0`, `dma_irq_broken=0`, `poll_runs=0` i wyraźny skok prędkości Wi-Fi.
