# Modul: gps
- Etap: sonda WMT/STP zakończona i przełączona na opt-in (`pd10.gps_probe=1`); blokada architektoniczna (host-based GNSS DSP)
- Slowa kluczowe logow: gps,stpgps,mnl,nmea,pmtk,wmt,stp,118,187,tmask,tx_rc
- Ostatni dzialajacy punkt: PD10 (`boot-0e5a3100`): warstwa WMT/STP dla GPS działa w 100% (`reg_hw=0x8a11`, `reg_sync=0x4434`, `wr=0`, `func_on=0`, `tx_rc=0`, `func_off=0`, `err=-` przy `wlan0` i `hci0`), brak RX (`rx_frames=0`, `tmask=0x0`) bo MT6620 GPS to host-based DSP bez generatora NMEA w ROM (wymaga binarnego solvera DSP/MNL po stronie hosta + AP `GPIO118`/`GPIO187`).
- Ostatnia zmiana: w `current/payload/init` przełączono `PD10_GPS_PROBE` na jawny opt-in z `/proc/cmdline` (`pd10.gps_probe=1`), aby nie blokować pętli `pd10-wmt`/`hci0` przez 10 s na każdym boocie.
- Oczekiwane na urzadzeniu: czysty boot `wlan0` + `hci0` bez 10 s pauzy sondy GPS (sonda nadal dostępna po dodaniu `pd10.gps_probe=1`).
- Nastepny krok: decyzja o dalszej drodze — lokalny bridge `STP task=2` (`/dev/stpgps`) + `GPIO118`/`GPIO187` pod otwarty solver GNSS, albo obsługa zewnętrznego USB-GPS (NMEA/`gpsd`).
