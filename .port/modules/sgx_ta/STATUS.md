# Modul: sgx_ta
- Etap: wdrożono dwa przebiegi `TA_PROBE STOP=FLUSH` (`s[10]=0xc0000000`) i `TA_PROBE END_ONLY` (`STATE` + `END` bez `DRAW`) — gotowy do buildu ARM i testu na PD10.
- Slowa kluczowe logow: sgx,ta,vdm,dpm,pds,bif,mte,usse,c2060000
- Ostatni dzialajacy punkt: `boot-b02cdf82` (`b207-e8c9e82`): `STOP=STATE` dał `pds_pc=00004c0c clkstat=00100008`, `STOP=DRAW` dał `pds_pc=00000000 clkstat=001800d8`.
- Ostatnia zmiana: w `pd10-sgx-test.c` zamieniono `TA_PROBE` na `STOP=FLUSH` i `END_ONLY` (z wyczyszczeniem `0x1d000..0x1d1ff` i odczytem `PSG_NZ`).
- Oczekiwane na urzadzeniu: sprawdzenie, czy `STOP=FLUSH` osiąga `pds_pc=00005404` (`TA_FLUSH_PDS`) oraz czy `END_ONLY` daje identyczne `PSG_NZ=7`.
- Nastepny krok: zbudować obraz ARM, uruchomić na PD10 i sprawdzić `TA_PROBE` w `sgx-ta.txt` oraz `TA_REGS post:` w `kernel-boot.log`.
