# Modul: sgx_ta
- Etap: wdrożono `PSG[16..23]`, skan `TA_OUT SCAN=1b000..320000` oraz test A/B `TA_OUT2 S0=90c1` — gotowy do buildu ARM i testu na PD10.
- Slowa kluczowe logow: sgx,ta,vdm,dpm,pds,bif,mte,usse,c2060000
- Ostatni dzialajacy punkt: `boot-56f205d4` (`b202-97356ad`): Stage 6–9 **PASS**, 4× `TA_SUBMIT=PASS TA_IRQ=1 EVENT=80002000 BIF=00008000/00000000 pds_pc=0000580c`, **`PSG[0]=0x02000000`**, **`PSG[15]=0x02001002`**, `POOL_NONZERO=0`.
- Ostatnia zmiana: w `pd10-sgx-test.c` dodano `PSG16`, skan `0x1b000..0x320000` oraz test A/B `TA_OUT2 S0=90c1` (`TA_STATE_DATA s[0]: 0xd4c1 -> 0x90c1`).
- Oczekiwane na urzadzeniu: ustalenie, czy `s[0]=0x90c1` odblokowuje zapis do `TA_POOL` (`POOL_NONZERO > 0`) oraz gdzie dokładnie w `0x1b000..0x320000` pisze TA.
- Nastepny krok: zbudować obraz ARM, uruchomić na PD10 i sprawdzić `TA_OUT` / `TA_OUT2` w `sgx-ta.txt`.
