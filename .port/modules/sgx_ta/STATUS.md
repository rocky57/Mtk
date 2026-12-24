# Modul: sgx_ta
- Etap: wdrożono brakujące rejestry `EUR_CR_MTE_WCOMPARE` (`0x0240`), `EUR_CR_MTE_WCLAMP` (`0x0244`) i `EUR_CR_MTE_SCREEN` (`0x0248` = `0x0003f03f` dla `64×64`) — gotowy do buildu ARM i testu na PD10.
- Slowa kluczowe logow: sgx,ta,vdm,dpm,pds,bif,mte,usse,c2060000
- Ostatni dzialajacy punkt: `boot-63e84d9f` (`b209-dddbab2`): pełny potok `TA_SUBMIT=PASS`, audyt `libGLESv2_mtk.so` potwierdził zgodność `sgx-ta.h`, ale wszystkie testy (`screen`, `NDC`, `NDC_012`) miały `bbox=000001ff/000001ff`, `POOL_NONZERO=0` przy niezapisanym `EUR_CR_MTE_SCREEN=0x00000000`.
- Ostatnia zmiana: w `pd10-sgx-probe.c` dodano zapis `0x0240=0`, `0x0244=0x3727c5ac`, `0x0248=0x0003f03f` oraz odczyt `mte_scr=%08x` w `TA_REGS post:`.
- Oczekiwane na urzadzeniu: `mte_scr=0003f03f`, zmiana `bbox=` z `000001ff/000001ff`, przydział stron w `TA_OUT DESC=` i `POOL_NONZERO > 0`.
- Nastepny krok: zbudować obraz ARM, uruchomić na PD10 i sprawdzić `sgx-ta.txt` oraz `TA_REGS post:` w `kernel-boot.log`.
