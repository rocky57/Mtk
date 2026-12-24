# Plan kroku — sgx_ta (po boot-b02cdf82 / b207-e8c9e82)
- Hipoteza: `b207` udowodnił, że **`TA_STATE_PDS` faktycznie się uruchamia** (`STOP=STATE`: `pds_pc=00004c0c`, `clkstat=00100008`), a dodanie **`INDEX_LIST` + `TA_VERTEX_PDS` (`s[2..7]`) istotnie zmienia stan GPU** (`STOP=DRAW`: `clkstat=001800d8`, `pds_pc=00000000`). Nadal trzeba potwierdzić, czy `TA_VERTEX_PDS` (`0x5008`) przechodzi do `TA_FLUSH_PDS` (`0x5404`) oraz czy 7 słów `01d000..01d168` powstaje bez udziału `s[2..7]`.
- Zakres/plik/funkcja: `current/payload/gpu/pd10-sgx-test.c` (`prepare_ta()`, zamiana `TA_PROBE`).
- Zmiana (bez zmian w kernelu):
  1. `STOP=FLUSH`: wstawić `0xc0000000` w `TA_STREAM[10]` (zostawiając `STATE` + `DRAW` + `FLUSH`) → sprawdzić `pds_pc=` (`0x5404` = `TA_FLUSH_PDS`) i `clkstat` oraz `bbox`.
  2. `END_ONLY`: skopiować `TA_STREAM[10..12]` na `TA_STREAM[2..4]` (wyłącznie `STATE` + `END`) → sprawdzić, czy `TA_OUT` da identyczne 7 słów `01d000..01d168`.
- Weryfikacja (host): `python3 current/payload/module/test-sgx-policy.py` i `git diff --check`.
- Weryfikacja (PD10): sprawdzić obie linie `TA_PROBE` w `sgx-ta.txt` oraz `TA_REGS post:` w `kernel-boot.log`.
