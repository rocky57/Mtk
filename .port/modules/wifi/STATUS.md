# Modul: wifi
- Etap: wdrożono krok `WIFI-IRQ-2` — sonda 2 kandydatów GIC SPI (`<0 41 8>, <0 42 4>`) na `mmc@c1240000` z osobnymi licznikami `irq_hits` w `pd10-extra-mmc.c`.
- Slowa kluczowe logow: wlan,sdio,c1240000,mt6620,sdio_irq_stats,irq_hits,dma_hw_irqs,hw_irqs,poll_runs
- Ostatni dzialajacy punkt: `boot-a62511bf`: `MT_SYSIRQ 42 Level-Low` dał `hw_irqs=0`, `dma_hw_irqs=0`, `dma_irq_broken=1`, Wi-Fi działa stabilnie ~300 KB/s na fallbacku.
- Ostatnia zmiana: w `unified.dts` wpisano `interrupts = <0 41 8>, <0 42 4>;`, w `pd10-extra-mmc.c` podpięto oba IRQ (`irq`/`irq2`) na `pd10_sdio_irq` z osobnymi licznikami `irq1_hits`/`irq2_hits` w `sdio_irq_stats`.
- Oczekiwane na urzadzeniu: `irq_hits > 0` na `SPI 41` albo `SPI 42 (level-high)` + `dma_hw_irqs > 0` + skok prędkości Wi-Fi.
- Nastepny krok: po wgraniu obrazu odczytać `=== sdio irq & timer ===` z `unified.txt`, zostawić wyłącznie zwycięskie SPI i wyłączyć polling.
