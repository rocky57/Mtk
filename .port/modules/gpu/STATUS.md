# Modul: gpu
- Etap: Faza 6 GLES2 1024×600 (`FAZA6_CUBE_1024x600`) — w `boot-4321e43c` (`b252-6d43e99`) potwierdzono `rgn_compact: out=2304/2560` oraz `wait_3d timeout: 1200ms large=1` (`ret=-110`, `evt=00000000/00000008`, `pds_pc=00020410`, `pbe_emit=00000000`).
- Slowa kluczowe logow: mali,gpu,drm,fbdev,egl,mesa,sgx,mmsys2,c2060000,larb3,gdc,bif,irq,FAZA6,rgn_empty
- Ostatni dzialajacy punkt: `boot-4321e43c` (`b252-6d43e99`): `STAGE6/7/8=PASS`, `STAGE9=GPU_HYBRID`, `PRESENT=DPI_DMA`, `TA3D_RESULT=PASS`, `FAZA5_RESULT=PASS`, `FAZA6_ZBUFFER=PASS`, `FAZA6_CUBE` `NZ=552960` (90%), `MID=ff3333/ff3333/ffd91a`.
- Ostatnia zmiana: `current/payload/module/pd10-sgx-probe.c` — zastąpiono kompaktowanie `rgn` oznaczaniem pustych slotów (`w0==0 && w1==0`) w miejscu wartością `0x18000000U` (`INVALID|EMPTY`), z czyszczeniem pośrednich `BIT(31)`, ustawieniem `BIT(31)` na `n_tiles - 1` i jednorazowym logiem `Stage 6 rgn_empty: %u/%u`.
- Oczekiwane na urzadzeniu: brak `GLES2_RENDER3D_FAIL`, `NZ=614400 ZERO=0`, `GLERR=0x0`, `FAZA6_CUBE_1024x600=PASS` i `FAZA6_RESULT=PASS`.
- Nastepny krok: przebudować, przetestować na PD10 i sprawdzić `sgx-ta.txt` oraz `rgn_empty` w `kernel-boot.log`.
