# Modul: sgx_ta
- Etap: w `boot-b29ea609` (`b225-ce996a8`) pełny sprzętowy potok `TA -> 3D -> PBE` na `64×64` ZADZIAŁAŁ (`TA_3D_64x64 ERR=0 IRQ=1 EVT=80040000 BIF=00008000/00000000 NZ=4096/4096 PX0=ff00ff00`). Dodano dokładne sprawdzanie `BAD_PIXELS` przez `stage6_bad_pixels(px, PD10_SGX_RENDER3D_GREEN)`.
- Slowa kluczowe logow: sgx,ta,vdm,dpm,pds,bif,mte,usse,c2060000
- Ostatni dzialajacy punkt: `boot-b29ea609` (`b225-ce996a8`): `TA_SUBMIT=PASS` (`POOL_NONZERO=54`), `TA_3D_64x64 ERR=0 NZ=4096/4096 PX0=ff00ff00`.
- Ostatnia zmiana: `current/payload/gpu/pd10-sgx-test.c` (`BAD_PIXELS` + `BG0` w `TA_3D_64x64`).
- Oczekiwane na urzadzeniu: `TA_3D_64x64 ERR=0 ... BAD_PIXELS=0 PX0=ff00ff00 BG0=ff0000ff` w `sgx-ta.txt`.
- Nastepny krok: zbudować obraz ARM, uruchomić na PD10 i potwierdzić `BAD_PIXELS=0` dla `TA_3D_64x64` oraz start `nano-home` na GPU.
