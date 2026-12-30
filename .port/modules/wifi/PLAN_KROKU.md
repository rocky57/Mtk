# Plan kroku: wifi (WIFI-IRQ-1 — sprzętowe przerwanie DMA XFER na IRQ 27 + diagnostyka SPI 42 i prędkości Wi-Fi)
Cel: potwierdzić działanie sprzętowego `IRQ 27` (`SPI 42`) na `c1240000.mmc` poprzez przerwanie zakończenia DMA `XFER`, usunąć polling `pd10_poll_fast()` w `dma_transfer()` i podnieść transfer Wi-Fi powyżej 600 KB/s–1 MB/s.
Dowód z `boot-1b661e37` (`unified.txt`):
- `irq=27 hw_irqs=0 poll_runs=2856 irq_en=1 int=00000000 inten=00000002 sdc_cfg=ff190000`, `27: 0 MT_SYSIRQ 42 Level c1240000.mmc`, `.hres_active: 0`.
- Skok z 60 KB/s → ~300 KB/s dało przejście na `HZ_250` (4 ms), ale `DAT1 IRQ` nadal nie strzeliło (`hw_irqs=0`), a `dma_transfer()` nadal czeka w `pd10_poll_fast()` (sleep 4 ms przy >100 µs!).
Audyt długu technicznego (Rule 3):
- W `pd10-extra-mmc.c` mamy już zarejestrowany handler `pd10_sdio_irq` na `IRQ 27`, ale używa go tylko dla `BIT(1)` (`SDIOIRQ`), zostawiając transfery DMA `CMD53` na pollingu `pd10_poll_fast()`.
Zmiany (1 krok, z bezpiecznym fallbackiem):
1. `current/payload/module/pd10-extra-mmc.c`:
   - W `pd10_sdio_irq` obsłużyć także przerwanie zakończenia DMA (`XFER | DATTO | DATCRC`), sygnalizując `struct completion dma_done` i zliczając `dma_hw_irqs` (w `sdio_irq_stats`).
   - W `dma_transfer()` dla `h->sdio && h->irq > 0`: przed `DMA_START` uzbroić `dma_done` i włączyć `INTEN` (`XFER|DATTO|DATCRC`), czekać `wait_for_completion_timeout(&h->dma_done, msecs_to_jiffies(20))`; jeśli sprzętowe `IRQ 27` nie nadejdzie (timeout), automatycznie wyłączyć tryb IRQ DMA (`dma_irq_broken=true`) i wrócić do `pd10_poll_fast()` (0 ryzyka zerwania Wi-Fi!).
   - W `pd10_poll_fast()` przywrócić `cap = 500U` µs dla przypadków fallbacku bez `hres_active`, żeby transfer nie wpadał w 4 ms jiffy.
Weryfikacja:
- Host: `test-storage.py`, `test-msdc-protocol.py`, `git diff --check`.
- PD10: sprawdzić `dma_hw_irqs` i `hw_irqs` w `unified.txt` (`sdio_irq_stats` + `/proc/interrupts`) oraz prędkość pobierania OTA (>600 KB/s).
