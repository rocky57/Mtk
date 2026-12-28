# Plan 1 kroku (emmc)
- Hipoteza: Zapis na partycje stanu eMMC (`/var/lib/pd10-ota`) jest przyciety do 1 MHz 1-bit PIO single-block (CMD24 + CMD13 co 512 B, ~40-60 KB/s), bo szybka sciezka zapisu (8 MHz + CMD25 do 16 blokow) w `pd10-extra-mmc.c` jest wlaczona tylko dla `ota_recovery_unlocked`. Dla 14 MB daje to 28 672 transakcji i wielominutowy zapis (timeout OTA).
- Zakres:
  - `current/payload/module/pd10-extra-mmc.c`: `exec_cmd()`, `pd10_read_quirk()`, `pd10_data_clock()`
  - `current/payload/module/pd10-emmc-state.h`: `pd10_emmc_write_ok_at()` (dopuszczenie CMD25 <= 16 blokow w PIO)
- Zmiana (1 maly krok):
  1. W `pd10-emmc-state.h` dopuscic `CMD25` (`blocks <= PD10_READ_BLOCKS`) dla zweryfikowanego zakresu state RW rowniez w trybie PIO (z zachowaniem twardych granic LBA ANDROID tail).
  2. W `pd10-extra-mmc.c` rozszerzyc warunek szybkiego zapisu PIO (`fast_write`: 8 MHz `h->io_limit` gdy `h->read_qualified` oraz `CMD25` do `PD10_READ_BLOCKS` gdy `h->read_multi`) na `emmc_state_rw` (tak samo jak dziala juz dla `ota_recovery_unlocked`), z automatycznym fallbackiem `pd10_downgrade()` przy bledzie.
- Weryfikacja:
  - Testy hostowe: `python3 current/payload/emmc/test-emmc.py` oraz `python3 tools/pd10-quality.py`.
  - Na PD10: test zapisu 14 MB (OTA lub `dd` na `/var/lib/pd10-ota`) — oczekujemy ~8-15x przyspieszenia (z minut do ~15-30 s), bez bledow CRC/timeout w `kernel-boot.log`.
