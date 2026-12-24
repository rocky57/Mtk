# Modul: gpu
- Etap: odblokowano `STAGE6=PASS` w `pd10-sgx-test.c` (diagnostyczny `STAGE6_TILE_WITH_MARKER` uruchamiany tylko przy awarii `STAGE6_TILE_NO_MARKER`), aby w kolejnym boocie wykonały się `STAGE7/8` oraz `nano-home` na GPU z naprawionym bitem `EMPTY` (`0x02000000U` w `pd10_scene_build`).
- Slowa kluczowe logow: mali,gpu,drm,fbdev,egl,mesa,sgx,mmsys2,c2060000,larb3,gdc,bif,irq
- Ostatni dzialajacy punkt: `boot-b29ea609` (`b225-ce996a8`): `CLEAR_OK=1`, `TRIANGLES_OK=32/32`, `STAGE6_TILE_NO_MARKER=PASS 256/256`, `TA_3D_64x64=PASS`.
- Ostatnia zmiana: `current/payload/gpu/pd10-sgx-test.c` (warunkowy `STAGE6_TILE_WITH_MARKER`).
- Oczekiwane na urzadzeniu: `STAGE6=PASS`, `STAGE7=PASS`, `STAGE8=PASS`, `sgx-shaders.txt` z `RGB565=PASS BATCH_QUADS=3 BAD_PIXELS=0`, oraz `sgx-nano-home.txt` z `RENDERER=GPU_RASTER`/`GPU_HYBRID` zamiast `CPU_SAFE`.
- Nastepny krok: zbudować obraz ARM, uruchomić na PD10 i sprawdzić `sgx-summary.txt`, `sgx-nano-home.txt`, `sgx-shaders.txt` i `sgx-ta.txt`.
