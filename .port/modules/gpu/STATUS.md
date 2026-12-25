# Modul: gpu
- Etap: Faza 6 GLES2 1024×600 (`FAZA6_CUBE_1024x600`) — fix macrotili TA->3D wdrożony lokalnie; STAGE6/7/8/9, `HARDWARE_TA3D`, `FAZA5` i `FAZA6_ZBUFFER` (64×64) już przechodzą na PD10 (`boot-78a28c8e`, `b246-b33a065`).
- Slowa kluczowe logow: mali,gpu,drm,fbdev,egl,mesa,sgx,mmsys2,c2060000,larb3,gdc,bif,irq,FAZA6
- Ostatni dzialajacy punkt: `boot-78a28c8e` (`b246-b33a065`): `STAGE6/7/8=PASS`, `STAGE9=GPU_HYBRID`, `PRESENT=DPI_DMA`, `TA3D_RESULT=PASS`, `FAZA5_RESULT=PASS`, `FAZA6_ZBUFFER=PASS`.
- Ostatnia zmiana: `pd10-sgx-probe.c` — ustawiono bit 31 (`0x80000000U`, `NUMBER=16`) w `EUR_CR_TE_MTILE1` dla `>64×64` oraz dodano kompakcję in-place nagłówków regionów TA->3D (usunięcie pustych slotów `0/0` i pośrednich `BIT(31)`).
- Oczekiwane na urzadzeniu: w `sgx-ta.txt` `FAZA6_CUBE_DBG NZ=614400 ZERO=0`, `MID != 000000`, `FAZA6_CUBE_1024x600=PASS` i `FAZA6_RESULT=PASS`.
- Nastepny krok: przetestować na PD10 i zweryfikować `FAZA6_RESULT=PASS` w `sgx-ta.txt`.
