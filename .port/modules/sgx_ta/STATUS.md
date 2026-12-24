# Modul: sgx_ta
- Etap: poprawiono `SGX531_EVT_CLEAR2=0xffffffffU` w `pd10-sgx-probe.c` i podmieniono `TA_MATRIX` w `pd10-sgx-test.c` na 12 izolowanych testów `vp[]`/`vertex[]`/`TA_VERTICES` — gotowy do buildu ARM i testu na PD10.
- Slowa kluczowe logow: sgx,ta,vdm,dpm,pds,bif,mte,usse,c2060000
- Ostatni dzialajacy punkt: `boot-3fc02f04` (`b213-42340e4`): macierz udowodniła, że `VP_HALT` zmienia `mte_sig: 01816213->00181611`, `te_sig: 94458f17->00000000`, `SCAN_NZ: 7->0` (czyli `TA_VERTEX_PDS` się wykonuje!), a zmiany `TA_VERTICES`/`TA_INDICES` nie zmieniały sygnatur ani o 1 bit.
- Ostatnia zmiana: `EVT_CLEAR2` ustawione na `0xffffffffU`; 12 testów `BASE`, `VP_HALT`, `VP_NO_DOUTU`, `VTX_NO_EMIT`, `VP_CNT4`, `VP_STRIDE0`, `VP_ATTR16`, `VTX_ALL_16`, `VTX_ALL_0`, `S0_90C1`, `S0_9001`, `BIG_SCR_CCW`.
- Oczekiwane na urzadzeniu: `ERR=0` na wszystkich biegach oraz wskazanie, czy `VTX_ALL_16` vs `VTX_ALL_0`, `VTX_NO_EMIT` lub `VP_*` zmienia `mte_sig`/`te_sig`/`bbox`/`POOL_NZ`.
- Nastepny krok: zbudować obraz ARM, uruchomić na PD10 i sprawdzić 12 wyników `TA_MATRIX` oraz `TA_REGS post:`.
