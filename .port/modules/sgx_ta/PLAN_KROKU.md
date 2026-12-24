# Plan kroku — sgx_ta (test rejestrów DPM w kernelu)
- Hipoteza: w `pd10-sgx-probe.c` porównanym 1:1 z `sgx531defs.h` i logiem `boot-312c938e` brakuje 3 zapisów DPM:
  1. `EUR_CR_DPM_PDS_PAGE_THRESHOLD` (`0x0614`) zostaje na resetowym `0x00002000` (8192 stron > pula 768).
  2. `EUR_CR_DPM_TA_GLOBAL_LIST` (`0x0628`) ma `768+16=784` (> pula 768).
  3. `EUR_CR_DPM_STATE_CONTEXT_ID` (`0x0630`) zostaje na `0` — a `dpm700/70c/710/724` wszystkie wynoszą `00000000`.
- Zakres/plik/funkcja: `current/payload/module/pd10-sgx-probe.c` (`TA_SUBMIT`), cofnięta ślepa macierz `s[2..6]` z `pd10-sgx-test.c`.
- Zmiana:
  - Ustawić `0x0614 = 768U`, `0x0628 = 768U`, `0x0630 = 0x00000007U` (`LS|DALLOC|ALLOC`).
  - Dodać odczyt `dpm614=%08x dpm630=%08x` do `TA_REGS post:` i wyzerować `0x0614`/`0x0630` po teście.
- Weryfikacja (host): `test-sgx-policy.py`, `git diff --check`.
- Weryfikacja (PD10): sprawdzić w `sgx-ta.txt` i `kernel-boot.log`, czy `dpm700`/`dpm724`/`bbox`/`POOL_NZ` ruszają z `0`.
