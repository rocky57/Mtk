# Modul: gpu
- Etap: w `boot-18b9b94d` (`b228-8314aee`) fix PBE `RGB565` (`r6 = 0x30008000U`) zadziałał idealnie (`P0=0000,0049,0092,00db A0=f800` dla `X=0..63`), a błąd `X=64 Y=0 GOT=0000 EXPECT=1240` wynikał z bitu `0x02000000U` (`EMPTY`) pomijającego kafle tła bez akcentu. Usunięto `0x02000000U` w `pd10_scene_build()`.
- Slowa kluczowe logow: mali,gpu,drm,fbdev,egl,mesa,sgx,mmsys2,c2060000,larb3,gdc,bif,irq
- Ostatni dzialajacy punkt: `boot-18b9b94d` (`b228-8314aee`): `STAGE6/7/8=PASS`, `FAZA2_RESULT=PASS`, `TA_3D_64x64 BAD_PIXELS=0`, `nano-home` `X=0..63` i `A0=f800` pixel-exact.
- Ostatnia zmiana: `pd10-sgx-stage6.h` (usunięcie `headers[3*i] |= 0x02000000U` i `&= ~0x02000000U`), `test-sgx-policy.py` (asercja na `0U`).
- Oczekiwane na urzadzeniu: `sgx-shaders.txt` -> `RGB565=PASS BATCH_QUADS=3 BAD_PIXELS=0 GUARD_CHANGED=0`, `sgx-nano-home.txt` -> `RENDERER=GPU_RASTER`/`GPU_HYBRID` (`FRAMES>=1`).
- Nastepny krok: zbudować obraz ARM, uruchomić na PD10 i zweryfikować `sgx-shaders.txt`, `sgx-nano-home.txt` oraz `sgx-display.txt`.
