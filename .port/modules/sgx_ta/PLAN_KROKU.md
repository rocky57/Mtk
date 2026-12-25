# Plan kroku: sgx_ta (regresja PASS — brak zmian wymaganych)
- Hipoteza (STAN): W `boot-428c2533/sgx-ta.txt` (`b249-5e756eb`) sprzętowy potok `TA -> 3D` na `64×64` oraz `FAZA5` przechodzą bezbłędnie: `TA_3D_64x64 ERR=0 IRQ=1 EVT=80040000 BIF=00008000/00000000 NZ=4096/4096 BAD_PIXELS=0`, `TA3D_RESULT=PASS`, `FAZA5_RESULT=PASS`. Jedyny otwarty problem OpenGL to timeout `-110` w `1024×600` (`FAZA6_CUBE_1024x600`), ujęty w `.port/modules/gpu/PLAN_KROKU.md`.
- Zakres: brak zmian w kodzie `sgx_ta` (utrzymanie regresji).
- Weryfikacja (PD10): zachowanie `TA3D_RESULT=PASS`, `BAD_PIXELS=0` i `FAZA5_RESULT=PASS` w `sgx-ta.txt`.
