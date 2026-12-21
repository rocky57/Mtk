# Plan 1 kroku: gpu (ksztalt trojkata w PD10_SGX_PAT_TRIANGLE)
- Hipoteza: `PD10_SGX_PAT_TRIANGLE` w `pd10-sgx-probe.c` dzieli bufor liniowo na pół (`i < dword_count / 2U`), więc zamiast trójkąta rysuje dwa równe pasy: żółty (`0xffe0`) i niebieski (`0x001f`).
- Zakres: `current/payload/module/pd10-sgx-probe.c` (`pd10_sgx_build_use_pattern`), `current/payload/home/test-sgx-ui.py` (weryfikacja wzorca).
- Zmiana: zastąpić warunek `i < (args->dword_count / 2U)` prostą maską 2D trójkąta (np. po wierszach i kolumnach w buforze wyjściowym) oraz zaktualizować oczekiwany wzór w `test-sgx-ui.py`.
- Weryfikacja: `python3 tools/pd10-quality.py` (testy UI i polityki SGX PASS) oraz `git diff --check`, a następnie test wizualny na PD10 w 4. presecie („WZOR”).
