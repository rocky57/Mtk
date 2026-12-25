# Modul: gpu
- Etap: w `boot-0ee3841c` (`b226-db4f405`) `nano-home` wykonał pełną klatkę `1024×600` na GPU (`IRQ=1 BIF=00008000/00000000`), zatrzymał się wyłącznie na `RGB565=FAIL X=0 Y=0 GOT=00ff EXPECT=0000`. Nałożono fix PBE `RGB565` (`r6 = 0x30008000U`) zgodny 1:1 ze stockowym `libGLESv2_mtk.so` (`0x369b4..0x36ab8`, `fmt[1]+0x68`).
- Slowa kluczowe logow: mali,gpu,drm,fbdev,egl,mesa,sgx,mmsys2,c2060000,larb3,gdc,bif,irq
- Ostatni dzialajacy punkt: `boot-0ee3841c` (`b226-db4f405`): `STAGE6/7/8=PASS`, `FAZA2_RESULT=PASS`, `TA_3D_64x64 BAD_PIXELS=0`, `nano-home IRQ=1 BIF=00008000/00000000`.
- Ostatnia zmiana: `pd10-sgx-stage6.h` (`r6 = 0x30008000U`, zachowanie `eot[12] = 0x01218380U`), `test-sgx-policy.py` (asercje `eot[6..7]` i `eot[12]`), `sgx-present.h` (log `P0`/`A0` przy `RGB565=FAIL`).
- Oczekiwane na urzadzeniu: `sgx-shaders.txt` -> `RGB565=PASS BATCH_QUADS=3 BAD_PIXELS=0 GUARD_CHANGED=0`, `sgx-nano-home.txt` -> `RENDERER=GPU_RASTER`/`GPU_HYBRID` (`FRAMES>=1`), brak `FRAME_ERR RET=-12`.
- Nastepny krok: zbudować obraz ARM, uruchomić na PD10 i sprawdzić `sgx-shaders.txt`, `sgx-nano-home.txt`, `sgx-display.txt` i `sgx-recovery.txt`.
