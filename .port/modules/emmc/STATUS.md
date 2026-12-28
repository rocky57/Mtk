# Modul: emmc
- Etap: weryfikacja szybkiego zapisu PIO (state RW: 8 MHz + CMD25 <= 16 blokow)
- Slowa kluczowe logow: sdcard, sd, mmc, emmc, CMD25, timeout
- Ostatni dzialajacy punkt: odczyt 8 MHz multi-block PIO; zapis state RW 1 MHz single-block PIO (wolny, timeout OTA przy 14 MB)
- Zmiana: dopuszczono CMD25 (<=16 blokow) w `pd10-emmc-state.h` oraz rozszerzono sciezke szybkiego zapisu PIO (8 MHz `h->io_limit` + CMD25) w `pd10-extra-mmc.c` na `emmc_state_rw` (z automatycznym `pd10_downgrade()` przy bledzie).
- Oczekiwane na urzadzeniu: zapis 14 MB w OTA / na `/var/lib/pd10-ota` przyspiesza ~8-15x (do ~15-30 s), bez bledow CRC/timeout.
- Nastepny krok: test OTA 14 MB na PD10 i sprawdzenie `kernel-boot.log`.
