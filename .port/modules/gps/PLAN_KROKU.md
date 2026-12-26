# Plan macierzy diagnostycznej 1 boot (gps)
- Hipoteza: W `boot-8c88e1f9/gps-probe.txt` wszystkie komendy WMT przeszły z `err=-` (`reg_hw=0x8a11`, `reg_sync=0x4434`, `wr=0`, `func_on=0`, `func_off=0`), więc MT6620 przyjmuje zasilanie GPS. Jednak `rx_frames=0` na `STP task=2` — sonda odrzuca ramki z innych `task` (`1,3,4,6`), słucha tylko 1.2 s po `func_on` (bez dłuższego startu DSP) i nadpisuje `0x80050110` wartością `0x0000` zamiast oryginalnego `0x4434`.
- Zakres:
  - `current/payload/radio/stp-runtime.h` (`gps_probe_matrix`, `gps_record_frame`, `gps_listen_soft`):
    1. Zapisać oryginalne `orig_sync` (`0x4434`) przed testami i **przywracać `orig_sync`** zamiast `0x0000` po każdym teście.
    2. Zliczać ramki dla **wszystkich** `STP task` (`tmask`/`other_n`/`fw6_n`) w `gps_probe_matrix()`, aby nie przegapić odpowiedzi spoza `task=2`.
    3. Rozszerzyć jednobootową macierz o niezależne warianty:
       - `M0_READ_HW`: odczyt `0x80000000` (`0x8a11`) i `0x80050110` (`orig_sync`).
       - `M1_LONG_LISTEN`: `func_on=0` + nasłuch **3000 ms** na wszystkich `STP task` + odczyt `0x80050110` w trakcie ON.
       - `M2_SYNC_PMTK`: `write_reg(0x80050110, 0x3000, 0x7000)` + `func_on=0` + TX `$PMTK605*31\r\n` i `$PMTK817,0*20\r\n` + nasłuch **2500 ms** + restore `orig_sync`.
       - `M3_TASK_SCAN`: `func_on=0` + wysłanie `$PMTK000*32\r\n` na `task=2` + zrzut `other_n`/`fw6_n`/`tmask` i ewentualnego `head` (32 B).
- Weryfikacja lokalna: `PD10_TEST_FIRMWARE=drivers/system_etc_firmware python3 current/payload/radio/test-wmt.py`, `git diff --check`.
- Weryfikacja na PD10 (1 boot): `gps-probe.txt` rozstrzyga, czy GPS odpowiada na innym `STP task` / `FW_MSG(6)` albo po dłuższym oknie 3 s, i czy `0x80050110` wraca czysto do `orig_sync`.
