# Modul: sgx_ta
- Etap: zaktualizowano `ta_check64()` w `sgx-ta.h` pod wyrównanie `b.pds == b.request_base` (`0x00400000`) i relatywne offsety `vdm`/`pds-mte` — gotowy do buildu ARM i testu na PD10.
- Slowa kluczowe logow: sgx,ta,vdm,dpm,pds,bif,mte,usse,c2060000
- Ostatni dzialajacy punkt: `boot-9befbe96` (`b196-6d5d93f`): pusty `0xc0000000` dał **zero BIF fault (`00008000/00000000`)** i `event2=00000010` (`TRIG_TA`); w `boot-e62eb0b0` (`b199-bc57eb8`) Stage 6–9 nadal **PASS**, a `ta_check64()` zatrzymał test przed `TA_SUBMIT`.
- Ostatnia zmiana: w `ta_check64()` zmieniono `b.pds != va + TA_STATE_PDS` na `b.pds != b.request_base` i wyliczono offsety `s[0]/s[6]/s[8]/s[10]` oraz `m[2]/m[4]` względem `b.pds`.
- Oczekiwane na urzadzeniu: `TA_BINDINGS=PASS`, `TA_SUBMIT_RUN=STARTED` i rzeczywisty wynik pełnego `TA_STREAM` z `pds_base=0x00400000` (Stage 6–9 nadal **PASS**).
- Nastepny krok: zbudować obraz ARM, uruchomić na PD10 i sprawdzić `sgx-ta.txt` oraz `TA_REGS` w `kernel-boot.log`.
