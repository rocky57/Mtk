# Modul: sgx_ta
- Etap: wdrożono testy `TA_PROBE TEST=NDC` i `TEST=NDC_012` na pełnym strumieniu (`STATE→DRAW→FLUSH→END`) — gotowy do buildu ARM i testu na PD10.
- Slowa kluczowe logow: sgx,ta,vdm,dpm,pds,bif,mte,usse,c2060000
- Ostatni dzialajacy punkt: `boot-7f212433` (`b208-cdd464f`): pełny potok `STATE (0x4c0c) → DRAW → FLUSH (0x5404) → END (0x580c)` przechodzi czysto (`EVENT=80002000`), ale `bbox=000001ff/000001ff`, `POOL_NONZERO=0`.
- Ostatnia zmiana: w `pd10-sgx-test.c` zamieniono `TA_PROBE` na `TEST=NDC` (wierzchołki `[-1..1]`) i `TEST=NDC_012` (`NDC` + indeksy `{0,1,2}` + `s[0]=0x90c1`).
- Oczekiwane na urzadzeniu: sprawdzenie, czy `POOL_NONZERO > 0` i czy `bbox=` zmienia się z `000001ff/000001ff`.
- Nastepny krok: zbudować obraz ARM, uruchomić na PD10 i sprawdzić `TA_PROBE` w `sgx-ta.txt` oraz `TA_REGS post:` w `kernel-boot.log`.
