# Plan kroku: wifi (WIFI-IRQ-5 — sonda GICD/INT_POL dla c1240000.mmc + czysta maska INT dla eMMC)
Hipoteza: w `boot-a83d73d2` `SPI 47 LEVEL_LOW` (`<0 47 8>`) całkowicie usunął `nobody cared`, ale mimo `int=00000080 inten=00000080` oraz zakończonych transferów DMA (`XFER=BIT(12)` w `INTEN`) licznik `27: 0 MT_SYSIRQ 47 Level` pozostał na `0`. Oznacza to albo rozjazd numeru/polaryzacji w `GICD`/`INT_POL_CTL`, albo brak propagacji linii IRQ z `MSDC3` do GIC.
Audyt długu technicznego (Rule 3):
- Na eMMC (`c1220000`, `!h->sdio`) maska `&~SDIOIRQ` w `exec_cmd()`/`reset_host()` zostawiła nieczyszczony bit 7 (`INT=00000180`); zachować `~SDIOIRQ` tylko gdy `h->sdio`.
Zmiany (1 jednobootowa sonda tylko-do-odczytu + porządek eMMC):
1. `current/payload/module/pd10-extra-mmc.c`:
   - W `reset_host()`, `recover_host()` i `exec_cmd()` używać `h->sdio ? (rd(h,INT)&~SDIOIRQ) : rd(h,INT)`.
   - W `sdio_irq_stats_show()` (wykonywane raz podczas zbioru logów) zmapować przez `of_iomap` węzły `"arm,cortex-a9-gic"` i `"mediatek,mt6577-sysirq"`, odczytać `pol[0..3]` (`INT_POL_CTL`), `en[1..4]` (`GICD_ISENABLER`), `pend` (`GICD_ISPENDR[1..4]`) przy `INTEN=0x80` oraz po 5 us przy `INTEN=0` (z natychmiastowym przywróceniem `INTEN` pod `int_lock`) i wypisać różnicę `pdiff[1..4]` + `cfg`/`ps`/`patch0`/`patch1`.
Weryfikacja:
- Host: `git diff --check`, `python3 current/payload/storage/test-msdc-protocol.py`.
- PD10: `sdio_irq_stats` w `unified.txt` jednoznacznie pokaże, który dokładnie bit `GICD_ISPENDR` (i z jaką polaryzacją w `INT_POL_CTL`) reaguje na `MSDC3 INTEN`, lub czy linia wyjściowa `MSDC3` w ogóle nie dochodzi do GIC.
