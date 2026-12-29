# Plan 1 kroku (gps)
- Hipoteza: `boot-0e5a3100/gps-probe.txt` rozstrzygnął sprawę jednoznacznie: warstwa WMT/STP MT6620 dla GPS działa w 100% (`reg_hw=0x8a11`, `reg_sync=0x4434`, `wr=0`, `func_on=0`, `tx_rc=0`, `func_off=0`, `err=-`), a cisza (`rx_frames=0`, `tmask=0x0`, `other_n=0`, `fw6_n=0`) wynika z architektury **host-based GNSS DSP** w MT6620 — układ nie ma w ROM generatora NMEA/`$PMTK` i wymaga binarnego protokołu DSP + solvera PVT po stronie hosta (w Androidzie zamknięte `mnld`/`libmnlp_mt6620`) oraz AP `GPIO118` (`GPS_SYNC`) / `GPIO187` (`GPS_LNA`).
- Zakres:
  - `current/payload/init`: wyłączyć automatyczne uruchamianie 10-sekundowej macierzy `PD10_GPS_PROBE` na każdym normalnym boocie (zostawić tylko przy jawnym `pd10.gps_probe=1` w `/proc/cmdline`, aby nie blokować pętli `pd10-wmt`/`hci0` przez 10 s przy każdym starcie).
  - `.port/modules/gps/STATUS.md`: zamknąć etap sondy WMT/STP z jasnym statusem blokady architektonicznej (brak otwartego solvera DSP/MNL dla MT6620).
- Dalsze opcje (osobny etap po decyzji użytkownika):
  - Opcja A: dodać w `pd10-wmt` lokalny bridge kanału `STP task=2` (odpowiednik `/dev/stpgps`) + `GPIO118`/`GPIO187` pod otwarty solver GNSS w userspace.
  - Opcja B: obsługa zewnętrznego odbiornika USB-GPS (standardowe NMEA/UBX + `gpsd`).
- Weryfikacja: `sh -n current/payload/init`, `git diff --check`, na PD10 czysty boot `wlan0` + `hci0` bez 10-sekundowej pauzy sondy GPS.
