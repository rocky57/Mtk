# Plan kroku: sgx_ta (regresja PASS — brak zmian wymaganych)
- Hipoteza (STAN): W `boot-78835418/sgx-ta.txt` (`b254-ef52446`) `TA_3D_64x64 ERR=0 IRQ=1 EVT=80040000 BIF=00008000/00000000 NZ=4096/4096 BAD_PIXELS=0`, `TA3D_RESULT=PASS` oraz `FAZA5_RESULT=PASS` przechodzą bez regresji. Otwarty problem to wyłącznie `FAZA6_CUBE_1024x600` (`ZERO=61440`, `-110`), ujęty w `.port/modules/gpu/PLAN_KROKU.md`.
- Zakres: brak zmian w kodzie `sgx_ta`.
- Weryfikacja (PD10): utrzymanie `TA3D_RESULT=PASS`, `BAD_PIXELS=0`, `FAZA5_RESULT=PASS` w `sgx-ta.txt`.
