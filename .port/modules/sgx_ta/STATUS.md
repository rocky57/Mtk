# Modul: sgx_ta
- Etap: dodano testy `TA_PROBE TEST=NO_DRAW` (`s[2]=0xc0000000U`) i `TEST=S4_BIT24` (`s[4]|=0x01000000U`) w `pd10-sgx-test.c` — gotowy do buildu ARM i testu na PD10.
- Slowa kluczowe logow: sgx,ta,vdm,dpm,pds,bif,mte,usse,c2060000
- Ostatni dzialajacy punkt: `boot-a62f0a1d` (`b211-76a5464`): `mte_sig=01816213/00000000 te_sig=94458f17/00000000 clip=00000000` identyczne co do bitu dla `screen`, `NDC` i `NDC_012 + s[0]=0x90c1` (dowód, że draw nie dociera do MTE/TE).
- Ostatnia zmiana: w `pd10-sgx-test.c` (`prepare_ta`) dodano `NO_DRAW` i `S4_BIT24` (userspace, bez zmian w module kernela).
- Oczekiwane na urzadzeniu: porównać `mte_sig`/`te_sig`/`bbox`/`POOL_NONZERO` w `kernel-boot.log` dla `NO_DRAW` i `S4_BIT24` względem `01816213`/`94458f17`.
- Nastepny krok: zbudować obraz ARM, uruchomić na PD10 i sprawdzić `sgx-ta.txt` oraz `TA_REGS post:` w `kernel-boot.log`.
