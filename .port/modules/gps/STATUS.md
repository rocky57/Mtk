# Modul: gps
- Etap: poprawka sub-opcode zapisu `cmd[4]=1` i okna `txseq` STP wdrożona (przed buildem CI + testem na PD10)
- Slowa kluczowe logow: gps,stpgps,mnl,nmea,pmtk,wmt,stp,118,187
- Ostatni dzialajacy punkt: PD10 (`boot-74ff4db9`): `gps-probe.txt` wykazał rozsynchronizowanie `txseq` przez `cmd[4]=0` w `gps_write_reg_soft` (zdeasemblowane `wmt_core_reg_rw_raw` w `mtk_stp_wmt.ko` wymaga `cmd[4]=1`).
- Ostatnia zmiana: poprawiono `cmd[4]=1` w `gps_write_reg_soft()`; w `soft_exchange_ctx()` i `gps_send_raw_soft()` `l->txseq` przesuwa się natychmiast po `f.ack == sent_seq` i nie czeka do timeoutu przy `f.len != expected`; przechwytywanie ramek `STP task=2` działa też podczas `gps_send_raw_soft()`, a ramki `BT` trafiają do `*vhci`; dodano test PTY w `test-wmt.py`.
- Oczekiwane na urzadzeniu: `M0_READ_HW` zwraca `reg_hw=0x8a11`, `M2_SYNC_REG` dostaje `wr=0`, a `M1..M3` pokazują rzeczywiste `func_on` i ramki `STP task=2` (NMEA/`$PMTK` vs binarny DSP/MNL) bez psucia `hci0`/`wlan0`.
- Nastepny krok: zielony build CI eMMC -> 1 boot na PD10 i odczyt `gps-probe.txt`.
