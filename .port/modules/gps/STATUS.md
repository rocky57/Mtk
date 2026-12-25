# Modul: gps
- Etap: macierz diagnostyczna 1 boot wdrożona (przed buildem CI + testem na PD10)
- Slowa kluczowe logow: gps,stpgps,mnl,nmea,pmtk,wmt,stp,118,187
- Ostatni dzialajacy punkt: PD10 (`boot-78835418`): MT6620 WMT/STP dziala (`hw=8a11`, patch E3), brak dotychczasowej obslugi GPS.
- Ostatnia zmiana: dodano `gps_probe_matrix()` w `stp-runtime.h` (uruchamiana raz z `PD10_GPS_PROBE` w `pd10-wmt.c` i `init`), 4 niezależne testy z restore stanu bazowego (`M0_FUNC_ONLY`, `M1_SYNC_REG`, `M2_PMTK_PING`, `M3_REG_READ`), nie-fatalne, zapis atomowy do `/run/pd10/gps-probe.txt`; eksport w `smb-upload.h` i USB CDC.
- Oczekiwane na urzadzeniu: tabela `FORMAT=PD10_GPS_PROBE_V1` w `gps-probe.txt` pokazująca `func_on`, `rx_frames`, `rx_bytes`, `head`, `ascii`, `func_off` i rejestry bez regresji `wlan0`/`hci0`.
- Nastepny krok: commit + push -> build CI eMMC -> 1 boot na PD10 i analiza `gps-probe.txt` (NMEA vs binarny MNL/DSP).
