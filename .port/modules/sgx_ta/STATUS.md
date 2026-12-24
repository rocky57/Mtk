# Modul: sgx_ta
- Etap: wdrożono odczyt `EUR_CR_TE_RGNBBOX_X` (`0x0228`), `EUR_CR_TE_RGNBBOX_Y` (`0x022C`) i `EUR_CR_TE_STATE` (`0x0274`) w `TA_REGS post:` — gotowy do buildu ARM i testu na PD10.
- Slowa kluczowe logow: sgx,ta,vdm,dpm,pds,bif,mte,usse,c2060000
- Ostatni dzialajacy punkt: `boot-c8e568a1` (`b205-355ba33`): Stage 6–9 **PASS**, `TA_SUBMIT=PASS`, `TA_OUT NZ=01d000=02000000 01d03c=02001002 01d078=02002004 01d0b4=02003006 01d0f0=02027006 01d12c=0204b006 01d168=0206f006`, `TA_OUT DESC` nietknięty, `POOL_NONZERO=0`.
- Ostatnia zmiana: w `pd10-sgx-probe.c` dopisano `bbox=%08x/%08x te_st=%08x` (`0x0228`/`0x022C`/`0x0274`) do `TA_REGS post:`.
- Oczekiwane na urzadzeniu: sprawdzenie, czy `bbox` zmienił się z `000001ff/000001ff` (trójkąt dotarł do TE) oraz jaki jest `te_st`.
- Nastepny krok: zbudować obraz ARM, uruchomić na PD10 i sprawdzić `bbox=... te_st=...` w `kernel-boot.log`.
