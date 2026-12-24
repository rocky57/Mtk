# Modul: sgx_ta
- Etap: podmieniono `TA_MATRIX` w `pd10-sgx-test.c` na 9 izolowanych testów `vertex[]`/`vp[]` (`BASE`, `VTX_NO_MOV`, `VTX_EMIT_ALT`, `VTX_SRC_PA1`, `VTX_SRC_SA0`, `VTX_SRC_C0`, `VP_ADDR_ZERO`, `VP_ADDR_SHR4`, `VTX_LIMM_32`) — gotowy do buildu ARM i testu na PD10.
- Slowa kluczowe logow: sgx,ta,vdm,dpm,pds,bif,mte,usse,c2060000
- Ostatni dzialajacy punkt: `boot-27d77353` (`b214-d57ae35`): `EVT_CLEAR2` naprawione (`ERR=0 IRQ=1` na wszystkich 9 poprawnych biegach); `VP_HALT`/`VP_NO_DOUTU`/`VTX_NO_EMIT` dały `ERR=110 mte_sig=00181611 te_sig=0`, a `VTX_ALL_16` vs `VTX_ALL_0` dały identyczne `01816213`/`94458f17`.
- Ostatnia zmiana: tylko userspace `pd10-sgx-test.c` (0 zmian w module kernela).
- Oczekiwane na urzadzeniu: zobaczyć w 1 boocie, czy `VTX_NO_MOV` / `VTX_SRC_*` / `VP_ADDR_*` / `VTX_LIMM_32` zmienia `mte_sig`/`te_sig`/`bbox`/`POOL_NZ`.
- Nastepny krok: zbudować obraz ARM, uruchomić na PD10 i sprawdzić 9 wyników `TA_MATRIX` oraz `TA_REGS post:`.
