# Plan kroku: wifi (WIFI-IRQ-6 — bezwarunkowy test przełączania INTEN=0 <-> SDIOIRQ na GICD_ISPENDR)
Hipoteza: w `boot-b35ac74e` `pol[1]=0x02208000` i `gic_en[1]=0x02208000` potwierdziły, że `SPI 47` (`bit 15`) jest włączony w GIC i odwrócony (`LEVEL_LOW`) w `INT_POL_CTL`, ale w chwili odczytu `sdio_irq_stats` wątek SDIO miał akurat `irq_en=0 inten=00000000`, więc warunek `if (inten_save)` pominął przełączenie `INTEN` i zwrócił `pdiff=0`.
Audyt długu technicznego (Rule 3):
- Tymczasowa sonda `GICD`/`sysirq` w `sdio_irq_stats_show()` jest tylko-do-odczytu (z pełnym przywróceniem `INTEN`) i zostanie usunięta natychmiast po zidentyfikowaniu aktywnego bitu GIC.
Zmiany (1 minimalna poprawka sondy):
1. `current/payload/module/pd10-extra-mmc.c` (`sdio_irq_stats_show`): zamiast `if (inten_save)`, pod `spin_lock_irqsave(&h->int_lock, flags)` zawsze wykonać: `wr(h,INTEN,0); (void)rd(h,INTEN); udelay(5);` -> odczyt `p0[0..3]`, następnie `wr(h,INTEN,SDIOIRQ); (void)rd(h,INTEN); udelay(5);` -> odczyt `p1[0..3]`, po czym przywrócić `wr(h,INTEN,inten_save)`. Dopisać surowe `p0_1=%08x p1_1=%08x` obok `pdiff[0..3]`.
Weryfikacja:
- Host: `git diff --check`, `python3 current/payload/storage/test-msdc-protocol.py`.
- PD10: `p0_1`, `p1_1` i `pdiff[0..3]` w `unified.txt` jednoznacznie wskażą, czy `INT=0x80 & INTEN=0x80` zmienia bit `SPI 47` (albo inny bit SPI) w `GICD_ISPENDR`.
