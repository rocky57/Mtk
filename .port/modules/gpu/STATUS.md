# Modul: gpu
- Etap: **UKOŃCZONE na sprzęcie!** W `boot-633cc094` (`b230-3a64d75`) `nano-home` działa w pełnym trybie **`GPU_HYBRID` z prezentacją `DPI_DMA` (double-buffering, VSYNC)** — zero błędów, zero `FRAME_ERR`, zero błędnych pikseli.
- Slowa kluczowe logow: mali,gpu,drm,fbdev,egl,mesa,sgx,mmsys2,c2060000,larb3,gdc,bif,irq
- Ostatni dzialajacy punkt: `boot-633cc094` (`b230-3a64d75`): `STAGE6/7/8=PASS`, `GPU_FULLSCREEN=PASS`, `FAZA2_RESULT=PASS`, `TA_3D_64x64 BAD_PIXELS=0`, `RGB565=PASS BATCH_QUADS=3 BAD_PIXELS=0 GUARD_CHANGED=0`, `RENDERER=GPU_HYBRID PRESENT=DPI_DMA VSYNC=3 FLIPS=1 BUFFERS=2 GPU_US=130371`.
- Ostatnia zmiana: `pd10-sgx-stage6.h` (`r6 = 0x30008000U` dla `RGB565_OUT` + zdegenerowany obiekt `dummy` zerowego pola w pustych kaflach).
- Oczekiwane na urzadzeniu: utrzymanie `STAGE9=GPU_HYBRID`, `PRESENT=DPI_DMA`, `RGB565=PASS` i `BAD_PIXELS=0`.
- Nastepny krok: brak wymaganych poprawek w `gpu`/`sgx_ta`. Opcjonalnie: test dłuższego działania (stabilność `FRAMES>=30`), optymalizacja `GPU_US` (aktualnie ~130 ms) lub przejście do kolejnego modułu / widoku testowego 3D.
