# Plan 1 kroku (gps)
- Hipoteza: W `boot-74ff4db9/gps-probe.txt` wszystkie `func_on=-1`, a `reg_sync=0x0000 reg_hw=0x0000` (nawet stały rejestr `0x80000000` nie zwrócił `0x8a11`!), choć `M2` zwróciło `func_off=0`. Przyczyna: `soft_exchange()` zwraca niemy `-1` (bez przyczyny/ramki/txseq), ignoruje kody błędów `write_reg`/`read_reg`, i działa synchronicznie przed `service_loop()` (blokując `hci0`).
- Zakres:
  - `current/payload/radio/pd10-wmt.c` + `current/payload/radio/stp-runtime.h`:
    1. Przenieść `gps_probe_matrix()` **za** start pętli `service_loop()` (wywoływana raz z bezpiecznego momentu po rejestracji `hci0` lub osobno w trybie `PD10_GPS_PROBE`, **nie** blokując `hci0` `Opcode 0x0c03`).
    2. W `soft_exchange()` dodać zwartą diagnostykę ostatniego błędu (`rc`, `errno`, `rx_type`, `rx_len`, `txseq`, `f.ack`, `rx_head4`) logowaną w `gps-probe.txt` per test (`err=...`).
    3. Najpierw zrobić czysty test `M0_READ_HW` (`0x80000000` -> oczekiwane `0x8a11` przed jakąkolwiek operacją `GPS`), a potem `M1_FUNC_ONLY` (`FUNC_CTRL(2,1)` bez zapisu `0x80050110`), `M2_SYNC_REG`, `M3_PMTK_PING` z pełnym sprawdzaniem zwrotów i bezpiecznym pominięciem kolejnego kroku jeśli `write_reg` nie przeszedł.
- Weryfikacja lokalna: `python3 current/payload/radio/test-wmt.py`, `git diff --check`.
- Weryfikacja na PD10 (1 boot): `M0_READ_HW` zwraca `0x8a11` (potwierdza zdrowy `txseq` STP), `gps-probe.txt` podaje dokładny `func_on`/`err` bez blokowania `hci0` ani `wlan0`.
