# Modul: sgx_ta
- Etap: podmieniono `TA_MATRIX` w `pd10-sgx-test.c` na 14 izolowanych testów `s[2..6]` i pozostałych bitów `s[0]` (`BASE`, `S2_0`, `S3_0`, `S4_0`, `S5_0`, `S5_NO_HI`, `S6_0`, `CLIP_0_0`, `CLIP_WIDE`, `S0_D4C9/DCC1/C4C1/D0C1/54C1`) — gotowy do buildu ARM i testu na PD10.
- Slowa kluczowe logow: sgx,ta,vdm,dpm,pds,bif,mte,usse,c2060000
- Ostatni dzialajacy punkt: `boot-312c938e` (`b217-3d4b804`): `CLIP_FULL` zmienił `mte_sig[0]` (`01816213` → `1f817c50`), `S0_F4C1` zawiesił TA (`ERR=110`, `te_sig=0`, `clkstat=00180038`), `S0_D441`→`00000303`, `S0_D481`→`0000e3b2`, `S0_D5C1`→`018562aa`, `S0_D4C0`→`040162bd`, `S0_D4C3/5/D1/E1`→`01816306`.
- Ostatnia zmiana: tylko userspace `pd10-sgx-test.c` (0 zmian w module kernela).
- Oczekiwane na urzadzeniu: zobaczyć w 1 boocie, które pole `s[2..6]` lub bit `s[0]` rusza `mte_sig[1]`/`te_sig`/`clip`/`bbox`/`POOL_NZ`.
- Nastepny krok: zbudować obraz ARM, uruchomić na PD10 i sprawdzić wyniki `TA_MATRIX` oraz `TA_REGS post:`.
