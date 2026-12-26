# Plan 1 kroku (gps)
- Hipoteza: Deasemblacja `wmt_core_reg_rw_raw` w stockowym `mtk_stp_wmt.ko` (`0x1350: movne r3,#1; moveq r3,#2`) wyjaśnia w 100% wynik `boot-74ff4db9/gps-probe.txt`: `gps_write_reg_soft()` w `stp-runtime.h:268` wysyła błędny sub-opcode `cmd[4]=0` zamiast `1` (zapis), a gdy MT6620 potwierdzi STP (`acked=true`) i odrzuci komendę inną długością/timeoutem, `soft_exchange()` nie inkrementuje `l->txseq` — zatruwając sekwencję STP dla wszystkich kolejnych komend (dlatego dopiero surowe TX w `M2` przesunęło `txseq` i odblokowało `func_off=0`).
- Zakres:
  - `current/payload/radio/stp-runtime.h` (`gps_write_reg_soft`): poprawić `cmd[4]` z `0` na `1` (`{1,8,16,0,1,1,0,1}` -> oczekiwane 8 B `{2,8,4,0,status,0,0,1}`).
  - `current/payload/radio/stp-runtime.h` (`soft_exchange`): przesuwać `l->txseq = (l->txseq + 1) & 7` natychmiast w chwili `f.ack == l->txseq` (`acked=true`) oraz przyjmować odpowiedź `f.type == type` także przy `f.len != expected` (logując faktyczne `f.len` i bajt statusu zamiast czekać do timeoutu).
  - `current/payload/radio/stp-runtime.h` (`gps_listen_soft`): przekazywać `vhci` do nasłuchu GPS, aby ramki `BT` nie przepadały w oknie `1500 ms`.
- Weryfikacja lokalna: `python3 current/payload/radio/test-wmt.py` (dodać test regresji `PD10_GPS_PROBE` z `cmd[4]==1` i zachowaniem `txseq`), `git diff --check`.
- Weryfikacja na PD10 (1 boot po zielonym CI): `M0_READ_HW` zwraca `reg_hw=0x8a11`, `M2_SYNC_REG` dostaje `wr=0`, a `M1..M3` zwracają rzeczywisty `func_on` i ramki `STP task=2` bez psucia `txseq` dla `hci0`/`wlan0`.
