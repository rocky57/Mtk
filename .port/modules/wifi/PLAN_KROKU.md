# Plan kroku: wifi (WIFI-IRQ-4 — fabryczny MSDC3 SPI 47 LEVEL_LOW + zachowanie bitu SDIOIRQ przy czyszczeniu INT)
Hipoteza: w `boot-74ea6565` `irq 27` (`MT_SYSIRQ 42 Level`) wywołał `nobody cared` (100000 przerwań w 234 ms przy `MSDC3 INTEN=0` i `IRQ_NONE`), bo `SPI 42` (`GIC 74`) to zupełnie inny peryferiał. Fabryczny dump `idle/proc_interrupts.txt` PD10 dowodzi wprost: `76=MSDC0 (SPI 44)`, `77=MSDC1 (SPI 45)`, **`79=MSDC3/MT6620 (SPI 47, 1 574 119 przerwań)`** z polaryzacją **`IRQ_TYPE_LEVEL_LOW` (`8`)** za `MT_SYSIRQ` (identycznie jak DPI/USB/SGX/JPEG/AFE i fabryczne `request_irq(..., IRQF_TRIGGER_LOW, ...)`).
Audyt długu technicznego (Rule 3):
- `current/payload/module/pd10-extra-mmc.c` ma 3 pozostałości starego błędnego bitu `SDIOIRQ=BIT(1)`: `wr(h,INT,rd(h,INT)&~BIT(1))` w `reset_host()` (L161), `recover_host()` (L267) i `exec_cmd()` (L499), co kasowałoby wiszący `SDIOIRQ (BIT(7))` na każdej komendzie!
- `recover_host()` zeruje `INTEN` przez `reset_host()`, nie przywracając `SDIOIRQ` gdy `sdio_irq_en==1`.
- Wątek `pd10_sdio_poll_fn` pozostawić jeszcze na ten 1 krok jako uśpiony fallback (0 CPU po pierwszym HW IRQ), a usunąć dopiero po potwierdzeniu `hw_irqs>0` na sprzęcie.
Zmiany (1 mały krok naprawczy):
1. `current/payload/unified.dts`: na `mmc@c1240000` zmienić `interrupts = <0 42 4>;` na `interrupts = <0 47 8>;` (fabryczne GIC 79 = SPI 47, `IRQ_TYPE_LEVEL_LOW`).
2. `current/payload/module/pd10-extra-mmc.c`: w `reset_host()`, `recover_host()` i `exec_cmd()` zamienić `&~BIT(1)` na `&~SDIOIRQ`; w `recover_host()` przy `h->sdio && h->irq>0 && atomic_read(&h->sdio_irq_en)` przywrócić `SDIOIRQ` w `INTEN` pod `int_lock`.
Weryfikacja:
- Host: `git diff --check`, `python3 current/payload/storage/test-msdc-protocol.py`.
- PD10: zero `nobody cared`, w `/proc/interrupts` aktywne `MT_SYSIRQ 47 Level c1240000.mmc`, w `sdio_irq_stats`: `hw_irqs > 0`, `dma_hw_irqs > 0`, `dma_irq_broken=0`, `poll_runs=0`, oraz skok transferu Wi-Fi.
