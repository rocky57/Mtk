# Modul: sgx_ta
- Etap: dodano read-only odczyt sprzętowych sygnatur `mte_sig` (`0x026c`/`0x0270`), `te_sig` (`0x02a0`/`0x02a4`) i `clip` (`0x0304`) w `TA_REGS post:` — gotowy do buildu ARM i testu na PD10.
- Slowa kluczowe logow: sgx,ta,vdm,dpm,pds,bif,mte,usse,c2060000
- Ostatni dzialajacy punkt: `boot-4f6d36e1` (`b210-db388a3`): `mte_scr=0003f03f` zapisany poprawnie, ale nadal `bbox=000001ff/000001ff`, `te_st=00000000`, `dpm700=0` i `POOL_NONZERO=0/786432` dla wszystkich 3 testów (`screen`, `NDC`, `NDC_012`).
- Ostatnia zmiana: w `pd10-sgx-probe.c` (`TA_REGS post:`) dodano odczyt `EUR_CR_MTE_SIG1`/`SIG2`, `EUR_CR_TE1`/`TE2` i `EUR_CR_CLIP_SIG1`.
- Oczekiwane na urzadzeniu: `mte_sig=0/0` potwierdzi problem przed MTE (`INDEX_LIST` / `TA_VERTEX_PDS` / `USE EMIT`); `mte_sig!=0` przy `te_sig=0` wskaże odrzucenie/clipping w MTE.
- Nastepny krok: zbudować obraz ARM, uruchomić na PD10 i sprawdzić linię `TA_REGS post:` w `kernel-boot.log`.
