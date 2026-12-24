# Modul: sgx_ta
- Etap: podmieniono `TA_MATRIX` w `pd10-sgx-test.c` na 14 izolowanych testów bitów `s[0]` i `CLIP_FULL` (`BASE`, `S0_D4C0/D4C2/D4C3/D4C5/D4D1/D4E1/D441/D481/D5C1/D6C1/F4C1/HI_1`, `CLIP_FULL`) — gotowy do buildu ARM i testu na PD10.
- Slowa kluczowe logow: sgx,ta,vdm,dpm,pds,bif,mte,usse,c2060000
- Ostatni dzialajacy punkt: `boot-771368c0` (`b216-ed4649a`): `S0_D4C0` zmienił `mte_sig[0]` (`01816213` → `040162bd`), `S0_0000` dał `00000303`, a `S0_94C1`, `S1_0`, `S7_0..S10_0`, `EMIT_W1/W4` dały identyczne `01816213`/`94458f17` (`POOL_NZ=0`).
- Ostatnia zmiana: tylko userspace `pd10-sgx-test.c` (0 zmian w module kernela).
- Oczekiwane na urzadzeniu: zobaczyć w 1 boocie, który bit `s[0]` albo `CLIP_FULL` ruszy `mte_sig[1]`/`te_sig`/`clip`/`bbox`/`POOL_NZ`.
- Nastepny krok: zbudować obraz ARM, uruchomić na PD10 i sprawdzić wyniki `TA_MATRIX` oraz `TA_REGS post:`.
