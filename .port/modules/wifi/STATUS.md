# Modul: wifi
- Etap: wdrożono krok `WIFI-IRQ-6` — bezwarunkowy test przełączania `INTEN=0 <-> SDIOIRQ` w `sdio_irq_stats_show()` (z surowym `p0_1`/`p1_1` i `pdiff[0..3]`).
- Slowa kluczowe logow: wlan,sdio,c1240000,mt6620,sdio_irq_stats,dma_hw_irqs,hw_irqs,poll_runs,nobody cared
- Ostatni dzialajacy punkt: `boot-b35ac74e`: `pol[1]=0x02208000` i `gic_en[1]=0x02208000` potwierdziły `SPI 47 LEVEL_LOW` w GIC, ale sonda pominęła przełączenie przy `inten=0`.
- Ostatnia zmiana: bezwarunkowy pomiar `p0`/`p1` przy `INTEN=0` i `INTEN=SDIOIRQ` z pełnym przywróceniem `inten_save` w `pd10-extra-mmc.c`.
- Oczekiwane na urzadzeniu: `p0_1`, `p1_1` i `pdiff[0..3]` w `unified.txt` wskażą, czy `MSDC3` zmienia bit `SPI 47` (albo inny bit) w `GICD_ISPENDR`.
- Nastepny krok: odczytać `sdio_irq_stats` z `unified.txt` po wgraniu obrazu.
