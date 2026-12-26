# Modul: gpu
- Etap: W `boot-8c88e1f9` (`b270-f8b8cba`) wyrównanie `mx=16, my=12` wyeliminowało wszystkie czarne kafle (`NZ=614400 ZERO=0`!) oraz zbiło `load=0.86, D_TASKS=0`. Dmesg ujawnił `rgn_compact: 3072/3072 (expected 2432)` (TE wypełnił 640 slotów poza ekranem `ty=38..47`, co zatrzymało EOT na `pds_pc=00020410`).
- Slowa kluczowe logow: mali,gpu,drm,fbdev,egl,mesa,sgx,mmsys2,c2060000,larb3,gdc,bif,irq,FAZA6,rgn_compact
- Ostatni dzialajacy punkt: `boot-8c88e1f9` (`b270-f8b8cba`): `STAGE6/7/8=PASS`, `TA3D_RESULT=PASS`, `FAZA5_RESULT=PASS`, `FAZA6_ZBUFFER=PASS`, `FAZA6_CUBE` `NZ=614400 ZERO=0`.
- Ostatnia zmiana: `pd10-sgx-probe.c` (`pd10_sgx_run_hw`: filtr `tx >= cols || ty >= rows` przy kompaktowaniu listy regionów `ISP_RGN_BASE`, zostawiający dokładnie `2432` kafle ekranowe i bit `END` na kaflu `(63,37)` == `LAST_TILE`).
- Oczekiwane na urzadzeniu: `Stage 6 rgn_compact: 2432/3072 (expected 2432)`, `IRQ=1 RET=0` oraz `FAZA6_CUBE_1024x600=PASS GLERR=0x0` (`FAZA6_RESULT=PASS`).
- Nastepny krok: build CI + weryfikacja `sgx-ta.txt` i `mesa-probe.txt` na PD10.
