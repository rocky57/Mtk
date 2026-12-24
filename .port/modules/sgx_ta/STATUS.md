# Modul: sgx_ta
- Etap: `boot-9a32ec79` (`b221-bc76948`) potwierdził `POOL_NZ=54` na `STOCK64`. Utrwalono poprawkę w `sgx-ta.h` (`ep[4]=((cols-1)<<16)|(rows-1)`, `s[7]=0x04001000`, `s[9..10]=0`) i usunięto tymczasową macierz `TA_MATRIX` z `pd10-sgx-test.c`.
- Slowa kluczowe logow: sgx,ta,vdm,dpm,pds,bif,mte,usse,c2060000
- Ostatni dzialajacy punkt: `boot-9a32ec79` (`b221-bc76948`): `STOCK64` `POOL_NZ=54`, `dpm724=00020002/00010001`, `mte_sig=c05eb34f/74cad9cb`, `te_sig=9af27727/e54f5c20`.
- Ostatnia zmiana: `sgx-ta.h` + usunięcie `TA_MATRIX` z `pd10-sgx-test.c`.
- Oczekiwane na urzadzeniu: `TA_OUT POOL_NONZERO=54/786432` bezpośrednio w głównym `TA_SUBMIT=PASS`.
- Nastepny krok: spiąć `TE_PSGREGION_BASE` (`bo_va + 0x1d000U`) jako `ISP_RGN_BASE` z Stage 6–8 (`TA -> ISP/TSP -> PBE`).
