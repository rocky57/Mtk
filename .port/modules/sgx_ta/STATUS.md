# Modul: sgx_ta
- Etap: wdrożono pełną sekwencję startu DPM + `DMS_CTRL` w `pd10-sgx-probe.c` (`0x0684`/`0x0680` free-list load, poprawne progi `0x0620/0x0624/0x0614/0x0628|0x10000`, clear `0x0694/0x0698/0x024c` na slocie 1 `0x0630=4->5`, `0x0a74|=0x08000000`, `0x0250=0x88`, `0x0218=0x01400000`) i odchudzono `TA_MATRIX` do 3 testów (`BASE`, `FLIP_IDX`, `BIG_TRI`).
- Slowa kluczowe logow: sgx,ta,vdm,dpm,pds,bif,mte,usse,c2060000
- Ostatni dzialajacy punkt: `boot-5e152231` (`b218-bc54b5a`): `TA_SUBMIT=PASS`, `dpm700=00000000/00000000/00000000`, `dpm724=0`, `POOL_NZ=0`.
- Ostatnia zmiana: kernel `pd10-sgx-probe.c` + userspace `pd10-sgx-test.c`.
- Oczekiwane na urzadzeniu: `TA_DPM_LOAD` z załadowaną freelistą (`dpm700=031f0020`), `dpm724`/`dpm72c != 0`, ruszenie `bbox`/`mte_sig[1]` i `POOL_NZ > 0`.
- Nastepny krok: zbudować obraz ARM, uruchomić na PD10 i sprawdzić `sgx-ta.txt` + `TA_DPM_LOAD` / `TA_REGS post:` w `kernel-boot.log`.
