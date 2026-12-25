# Modul: gpu
- Etap: Faza 6 GLES2 1024×600 (`FAZA6_CUBE_1024x600`) — w `boot-428c2533` (`b249-5e756eb`) pokrycie wzrosło do `NZ=552960` (90%), `Q=00001f/00001f/00001f/00001f`, `MID=ff3333/ff3333/ffd91a`; pozostał timeout `-110` (`irq=0 bif=00008000/00000000`).
- Slowa kluczowe logow: mali,gpu,drm,fbdev,egl,mesa,sgx,mmsys2,c2060000,larb3,gdc,bif,irq,FAZA6
- Ostatni dzialajacy punkt: `boot-428c2533` (`b249-5e756eb`): `STAGE6/7/8=PASS`, `STAGE9=GPU_HYBRID`, `PRESENT=DPI_DMA`, `TA3D_RESULT=PASS`, `FAZA5_RESULT=PASS`, `FAZA6_ZBUFFER=PASS`, `FAZA6_CUBE` 90% + kolorowe `MID`.
- Ostatnia zmiana: `pd10-sgx-probe.c` — podniesiono timeout `pd10_sgx_wait_3d` dla `large=true` z `400` do `1200 ms`, dodano logowanie `wait_3d timeout: %lldms` i jednorazowe `rgn_compact: out=%u/%u`.
- Oczekiwane na urzadzeniu: brak `GLES2_RENDER3D_FAIL`, `NZ=614400 ZERO=0`, `GLERR=0x0`, `FAZA6_CUBE_1024x600=PASS` i `FAZA6_RESULT=PASS` (lub dokładny czas timeoutu + `out/n_tiles` do kroku 2).
- Nastepny krok: przebudować, przetestować na PD10 i sprawdzić `sgx-ta.txt` / `kernel-boot.log`.
