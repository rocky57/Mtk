# Modul: gps
- Etap: rozszerzona 1-bootowa macierz diagnostyczna GPS (all-task + `tx_rc` + binarny ping DSP `04 24` + restore `orig_sync`) wdrożona (przed buildem CI + testem na PD10)
- Slowa kluczowe logow: gps,stpgps,mnl,nmea,pmtk,wmt,stp,118,187,tmask,tx_rc
- Ostatni dzialajacy punkt: PD10 (`boot-2b684605`): wszystkie komendy WMT przeszły (`reg_hw=0x8a11`, `reg_sync=0x4434`, `wr=0`, `func_on=0`, `func_off=0`, `err=-`) równolegle z `wlan0` i `hci0`, ale `rx_frames=0` na `STP task=2`.
- Ostatnia zmiana: w `stp-runtime.h` dodano zliczanie wszystkich kanałów STP (`tmask`, `other_n`, `fw6_n`), logowanie `tx_rc` z `gps_send_bytes_soft()`, przywracanie `orig_sync` (`0x4434`) zamiast `0x0000` oraz warianty `M0_READ_HW`, `M1_LONG_LISTEN` (3 s + `sync_on`), `M2_SYNC_PMTK` (`$PMTK605`/`$PMTK817`) i `M3_DSP_BIN_PING` (`04 24 ...` + `$PMTK000`); zaktualizowano `test-wmt.py`.
- Oczekiwane na urzadzeniu: `gps-probe.txt` w 1 boocie rozstrzygnie `tx_rc`, aktywność na innych `STP task`/`FW_MSG(6)` oraz reakcję na binarny ping DSP `04 24` bez regresji `wlan0`/`hci0`.
- Nastepny krok: commit + push -> build CI eMMC -> 1 boot na PD10 i analiza `gps-probe.txt`.
