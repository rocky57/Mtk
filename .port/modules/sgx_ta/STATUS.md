# Modul: sgx_ta
- Etap: **HARDWARE `TA_SUBMIT=PASS`!** Dodano readback wyjścia TA (`TA_OUT POOL_NONZERO`, `PSG`, `TPC`, `STATE`, `CTRL`) po `TA_SUBMIT=PASS`.
- Slowa kluczowe logow: sgx,ta,vdm,dpm,pds,bif,mte,usse,c2060000
- Ostatni dzialajacy punkt: `boot-99098cf1` (`b200-f613061`): Stage 6–9 **PASS** oraz **2× z rzędu `TA_SUBMIT=PASS ERRNO=0 TA_IRQ=1 EVENT=80002000 BIF=00008000/00000000 clkstat=00000008 pds_pc=0000580c`**.
- Ostatnia zmiana: w `pd10-sgx-test.c` dodano `DRM_IOCTL_PD10_SGX_BO_READ` po `TA_SUBMIT=PASS` i log `TA_OUT` dla `POOL_NONZERO`, `0x1d000` (`PSG`), `0x1e000` (`TPC`), `0x1b000` (`STATE`) i `0x1c000` (`CTRL`).
- Oczekiwane na urzadzeniu: niezerowe `TA_OUT` potwierdzające zapis nagłówków regionu i listy kafelków przez TA.
- Nastepny krok: zbudować obraz ARM, uruchomić na PD10, sprawdzić `TA_OUT` w `sgx-ta.txt`, następnie podpiąć wyjście TA do Stage 6–8 (`ISP_RGN_BASE`).
