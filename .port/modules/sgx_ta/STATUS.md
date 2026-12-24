# Modul: sgx_ta
- Etap: spięto `TA -> 3D (ISP/TSP -> PBE)` na `64×64` (`pd10_draw` z `reserved[0]=ta_handle` mapuje `ta_va`, ustawia `ISP_RGN_BASE=ta_va+0x1d000U`, `USE_CODE_BASE0=ta_va+0x19000U`, `PDS_EXEC_BASE=ta_va&0x0ff00000U`).
- Slowa kluczowe logow: sgx,ta,vdm,dpm,pds,bif,mte,usse,c2060000
- Ostatni dzialajacy punkt: `boot-9a32ec79` (`b221-bc76948`): `STOCK64` `POOL_NZ=54`.
- Ostatnia zmiana: `pd10-sgx-probe.c` (`pd10_draw` obsługa `ta_handle`) + `pd10-sgx-test.c` (`TA_3D_64x64`).
- Oczekiwane na urzadzeniu: `TA_OUT POOL_NONZERO=54/786432` oraz `TA_3D_64x64 ERR=0` z niezerowymi pikselami trójkąta w `out3d`.
- Nastepny krok: zbudować obraz ARM, uruchomić na PD10 i sprawdzić `TA_3D_64x64` w `sgx-ta.txt`, a potem przejść do `nano-home` na GPU.
