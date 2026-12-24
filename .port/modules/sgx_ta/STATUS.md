# Modul: sgx_ta
- Etap: wdrożono pełny zrzut niezerowych słów `TA_OUT NZ=` (do 16 par `off=val`) oraz deskryptora DPM `TA_OUT DESC=` — gotowy do buildu ARM i testu na PD10.
- Slowa kluczowe logow: sgx,ta,vdm,dpm,pds,bif,mte,usse,c2060000
- Ostatni dzialajacy punkt: `boot-43b77132` (`b203-18530fd`): Stage 6–9 **PASS**, `TA_SUBMIT=PASS TA_IRQ=1 EVENT=80002000 BIF=00008000/00000000 pds_pc=0000580c`, `SCAN=1b000..320000 NONZERO=7 FIRST=0001d000/02000000`, `PSG[15]=02001002`, `POOL_NONZERO=0`.
- Ostatnia zmiana: w `pd10-sgx-test.c` dodano wypisywanie wszystkich niezerowych par `off=val` (`TA_OUT NZ=`) i `TA_OUT DESC=` (`0x10000..0x1003b`), usunięto zbędny test A/B `TA_OUT2 S0=90c1`.
- Oczekiwane na urzadzeniu: odczyt wszystkich 7 niezerowych słów zapisanych przez TA w `0x1b000..0x320000` oraz stanu liczników stron w deskryptorze DPM po `TA_SUBMIT`.
- Nastepny krok: zbudować obraz ARM, uruchomić na PD10 i przeanalizować `TA_OUT NZ=` oraz `TA_OUT DESC=` w `sgx-ta.txt`.
