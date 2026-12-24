# Modul: sgx_ta
- Etap: wdrożono `PSG[8..15]` oraz test A/B `TA_OUT2` z odwróconym windingiem `{0,1,2}` — gotowy do buildu ARM i testu na PD10.
- Slowa kluczowe logow: sgx,ta,vdm,dpm,pds,bif,mte,usse,c2060000
- Ostatni dzialajacy punkt: `boot-22f625d0` (`b201-37dcb81`): Stage 6–9 **PASS**, 2× `TA_SUBMIT=PASS TA_IRQ=1 EVENT=80002000 BIF=00008000/00000000 pds_pc=0000580c`, **`PSG[0]=0x02000000`**, `POOL_NONZERO=0`.
- Ostatnia zmiana: w `pd10-sgx-test.c` dopisano `TA_OUT PSG8=...` oraz drugi przebieg `TA_OUT2 WIND=012` (indeksy `{0,1,2}`, wyzerowane `PSG[0..15]`) z odczytem `POOL_NONZERO`, `PSG`, `TPC`.
- Oczekiwane na urzadzeniu: `POOL_NONZERO > 0` w `TA_OUT2` (lub pełny podgląd `PSG[0..15]`), co wskaże dokładną przyczynę pustego regionu.
- Nastepny krok: zbudować obraz ARM, uruchomić na PD10 i sprawdzić `TA_OUT` / `TA_OUT2` w `sgx-ta.txt`.
