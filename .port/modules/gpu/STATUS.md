# Modul: gpu
- Etap: przygotowano pełny, stabilny start `nano-home` na GPU: naprawiono bit `EMPTY` (`0x02000000U` w `pd10_scene_build`), odblokowano `STAGE6=PASS` (warunkowy `STAGE6_TILE_WITH_MARKER`) oraz dodano trwały bufor DMA `s->pb_cpu` w `pd10_draw` (zero per-frame `dma_alloc_coherent`, brak fałszywego `FRAME_ERR RET=-12`).
- Slowa kluczowe logow: mali,gpu,drm,fbdev,egl,mesa,sgx,mmsys2,c2060000,larb3,gdc,bif,irq
- Ostatni dzialajacy punkt: `boot-b29ea609` (`b225-ce996a8`): `CLEAR_OK=1`, `TRIANGLES_OK=32/32`, `STAGE6_TILE_NO_MARKER=PASS`, `TA_3D_64x64 ERR=0 NZ=4096/4096 PX0=ff00ff00`.
- Ostatnia zmiana: `current/payload/module/pd10-sgx-probe.c` (stały bufor `s->pb_cpu` + przeniesienie `FRAME_ERR` po `pd10_sgx_run_hw`).
- Oczekiwane na urzadzeniu: `STAGE6=PASS`, `STAGE7=PASS`, `STAGE8=PASS`, `TA_3D_64x64 BAD_PIXELS=0`, `sgx-shaders.txt` z `RGB565=PASS BATCH_QUADS=3 BAD_PIXELS=0`, oraz `sgx-nano-home.txt` z `RENDERER=GPU_RASTER`/`GPU_HYBRID` (`FRAMES>=1`) zamiast `CPU_SAFE`.
- Nastepny krok: zbudować obraz ARM, uruchomić na PD10 i sprawdzić `sgx-summary.txt`, `sgx-nano-home.txt`, `sgx-shaders.txt`, `sgx-display.txt` i `sgx-ta.txt`.
