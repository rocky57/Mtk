# Plan kroku — sgx_ta (po boot-9b5ddd68 / b206-aa39a4e)
- Hipoteza: `TA_REGS post:` potwierdził jednoznacznie **`bbox=000001ff/000001ff te_st=00000000`** (identycznie jak `pre`), mimo że `pds_pc=0000580c` (`TA_END_PDS`). Żaden trójkąt nie dociera więc z MTE do TE — problem leży wyłącznie przed TE (`TA_STATE_PDS`, `INDEX_LIST` lub `TA_VERTEX_PDS` w `sgx-ta.h`).
- Zakres/plik/funkcja: `current/payload/gpu/pd10-sgx-test.c` (`prepare_ta()`, po głównym `TA_OUT`).
- Zmiana: dodać dwa krótkie przebiegi diagnostyczne na tym samym BO (bez zmian w kernelu):
  1. `STOP_AFTER_STATE`: zapisać `0xc0000000` w `TA_STREAM[2]` → `TA_REGS post: pds_pc=` pokaże, czy `TA_STATE_PDS` (`0x4c00`) faktycznie się wykonuje.
  2. `STOP_AFTER_DRAW`: przywrócić `TA_STREAM[2]`, zapisać `0xc0000000` w `TA_STREAM[8]` → `TA_REGS post: pds_pc=` pokaże, czy `TA_VERTEX_PDS` (`0x5000`) faktycznie się wykonuje (zamiast zostać pominiętym przez `INDEX_LIST`).
- Weryfikacja (host): `python3 current/payload/module/test-sgx-policy.py` i `git diff --check`.
- Weryfikacja (PD10): sprawdzić wartości `pds_pc=` dla obu dodatkowych `TA_REGS post:` w `kernel-boot.log` oraz linie `TA_PROBE` w `sgx-ta.txt`.
