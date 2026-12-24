# Modul: sgx_ta
- Etap: `boot-7e2d3995` (`b219-d7390bd`) potwierdził pełny `TA_DPM_LOAD` (`fl_ta=1 fl_3d=2 clr=100240 tpc=800 dpm700=031f0020 dms=08208200`), ale `dpm724/72c=0`, `bbox=01ff/01ff`, `POOL_NZ=0`.
- Slowa kluczowe logow: sgx,ta,vdm,dpm,pds,bif,mte,usse,c2060000
- Ostatni dzialajacy punkt: `boot-7e2d3995` (`b219-d7390bd`): `TA_DPM_LOAD` PASS, `TA_SUBMIT=PASS`.
- Ostatnia zmiana: ustawiono `EUR_CR_MTE_CTRL` (`0x023c`) na `0x000001a2` (bit 8 `NUM_PARTITIONS`) w `pd10-sgx-probe.c` oraz macierz `BASE` / `VP9_STOCK` (`0x2f032143`) / `VP9_BIG` w `pd10-sgx-test.c`.
- Oczekiwane na urzadzeniu: któryś wariant ruszy `dpm724/72c != 0`, `bbox != 01ff/01ff`, `mte_sig[1] != 0` i `POOL_NZ > 0`.
- Nastepny krok: zbudować obraz ARM, uruchomić na PD10 i sprawdzić `sgx-ta.txt` + `TA_REGS post:` w `kernel-boot.log`.
