# Modul: sgx_ta
- Etap: podmieniono `TA_MATRIX` w `pd10-sgx-test.c` na 11 izolowanych testów `TA_STATE_DATA`/`EMIT` (`BASE`, `S0_0000`, `S0_94C1`, `S0_D4C0`, `S1_0`, `S7_0`, `S8_0`, `S9_0`, `S10_0`, `EMIT_W1`, `EMIT_W4`) — gotowy do buildu ARM i testu na PD10.
- Slowa kluczowe logow: sgx,ta,vdm,dpm,pds,bif,mte,usse,c2060000
- Ostatni dzialajacy punkt: `boot-cecedbf7` (`b215-0a67791`): `VP_ADDR_ZERO`/`SHR4` potwierdziły `vp[0]=0x411000` jako adres DMA (`BIF=c002`), `VTX_EMIT_ALT` zawisł (`mte_sig=00181611`), a `VTX_NO_MOV`/`VTX_LIMM_32`/`VTX_SRC_*` dały identyczne `01816213`/`94458f17`.
- Ostatnia zmiana: tylko userspace `pd10-sgx-test.c` (0 zmian w module kernela).
- Oczekiwane na urzadzeniu: zobaczyć w 1 boocie, które pole `s[]` albo `EMIT_W*` zmienia `mte_sig`/`te_sig`/`bbox`/`POOL_NZ`.
- Nastepny krok: zbudować obraz ARM, uruchomić na PD10 i sprawdzić 11 wyników `TA_MATRIX` oraz `TA_REGS post:`.
