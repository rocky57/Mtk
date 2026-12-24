# Modul: sgx_ta
- Etap: wdrożono dwa przebiegi diagnostyczne `TA_PROBE STOP=STATE` (`s[2]=0xc0000000`) i `TA_PROBE STOP=DRAW` (`s[8]=0xc0000000`) — gotowy do buildu ARM i testu na PD10.
- Slowa kluczowe logow: sgx,ta,vdm,dpm,pds,bif,mte,usse,c2060000
- Ostatni dzialajacy punkt: `boot-9b5ddd68` (`b206-aa39a4e`): `TA_SUBMIT=PASS`, `TA_REGS post: bbox=000001ff/000001ff te_st=00000000 pds_pc=0000580c`, `TA_OUT NZ=01d000..01d168`, `DESC` nietknięty, `POOL_NONZERO=0`.
- Ostatnia zmiana: w `pd10-sgx-test.c` dodano `TA_PROBE STOP=STATE` i `TA_PROBE STOP=DRAW` (bez zmian w kernelu).
- Oczekiwane na urzadzeniu: sprawdzenie `pds_pc=` dla obu dodatkowych `TA_REGS post:` w `kernel-boot.log` (`0x4c00` = `TA_STATE_PDS`, `0x5000` = `TA_VERTEX_PDS`).
- Nastepny krok: zbudować obraz ARM, uruchomić na PD10 i wskazać dokładny blok VDM/PDS do naprawy w `sgx-ta.h`.
