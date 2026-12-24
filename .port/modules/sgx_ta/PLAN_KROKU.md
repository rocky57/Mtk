# Plan 1 kroku: sgx_ta (b199-bc57eb8: ta_check64() odrzucił nowe pds_base przed TA_SUBMIT)
- Hipoteza: W `boot-e62eb0b0` (`b199-bc57eb8`) test zatrzymał się na `PREPARE_EXIT=1 TA_BINDINGS=FAIL FIELD=bindings`, ponieważ `ta_check64()` w `current/payload/gpu/sgx-ta.h` (linie 269, 278–280, 284) nadal sprawdzał stare `b.pds == va + TA_STATE_PDS` zamiast `b.pds == (va & 0x0ff00000U)` (wyrównanie sprzętowe `EUR_CR_PDS_EXEC_BASE_ADDR_MASK`). `TA_SUBMIT` nie został nawet uruchomiony.
- Zakres: `current/payload/gpu/sgx-ta.h` (`ta_check64()`).
- Zmiana:
  1. W `ta_check64()` zmienić warunek `b.pds != va + TA_STATE_PDS` na `b.pds != b.request_base`.
  2. Obliczać oczekiwane offsety w sprawdzeniach `vdm` (`s[0]`, `s[6]`, `s[8]`, `s[10]`) oraz `pds-mte` (`m[2]`, `m[4]`) względem `b.pds` (`(va + TA_*_PDS - b.pds) >> 4`).
- Weryfikacja: host `python3 current/payload/module/test-sgx-policy.py`; na PD10 w `sgx-ta.txt` i `kernel-boot.log` sprawdzić, że `TA_BINDINGS=PASS`, `TA_SUBMIT_RUN=STARTED` i zobaczyć wynik pełnego `TA_STREAM` z poprawionym `pds_base = 0x00400000` (Stage 6–9 nadal **PASS**).
