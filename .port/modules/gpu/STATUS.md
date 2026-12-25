# Modul: gpu
- Etap: porównanie `b228` vs `b229` potwierdziło, że bit `EMPTY` (`0x02000000U`) pomija tło na pustych kaflach, a goły terminator `0xc0000000U` bez `EMPTY` zawiesza ISP (`PBE_EMIT=0000000f`). Dodano zdegenerowany obiekt `dummy` zerowego pola (`0x2e00U/4`, wierzchołki `xy(0,0)`) w pustych kaflach `pd10_scene_build()`, identycznie jak w działającym `pd10_frame_state()`.
- Slowa kluczowe logow: mali,gpu,drm,fbdev,egl,mesa,sgx,mmsys2,c2060000,larb3,gdc,bif,irq
- Ostatni dzialajacy punkt: `boot-9bbd6402` (`b229-75b0d3a`): `STAGE6/7/8=PASS`, `FAZA2/3/4=PASS`, `GPU_FULLSCREEN=PASS` (`RGN=0022a000 RET=0`), `TA_3D_64x64 BAD_PIXELS=0`.
- Ostatnia zmiana: `pd10-sgx-stage6.h` (obiekt `dummy` zamiast gołego `0xc0000000U` w pustych kaflach `pd10_scene_build()`), `test-sgx-policy.py` (asercja `pb[0x4000/4..+2]`).
- Oczekiwane na urzadzeniu: `sgx-shaders.txt` -> `RGB565=PASS BATCH_QUADS=3 BAD_PIXELS=0 GUARD_CHANGED=0`, `sgx-nano-home.txt` -> `RENDERER=GPU_RASTER`/`GPU_HYBRID` (`FRAMES>=1`).
- Nastepny krok: zbudować obraz ARM, uruchomić na PD10 i zweryfikować `sgx-shaders.txt`, `sgx-nano-home.txt` oraz `sgx-display.txt`.
