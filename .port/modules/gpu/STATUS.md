# Modul: gpu
- Etap: naprawiono bit `EMPTY` w `pd10_scene_build()` (`pd10-sgx-stage6.h:495,526`: `0x40000000U` -> `0x02000000U`, potwierdzony sprzętowo przez TA w `boot-9a32ec79`), który powodował `FAIL_PHASE=wait FRAMES=0 IRQ=0` i fallback `nano-home` na `CPU_SAFE`.
- Slowa kluczowe logow: mali,gpu,drm,fbdev,egl,mesa,sgx,mmsys2,c2060000,larb3,gdc,bif,irq
- Ostatni dzialajacy punkt: `boot-9a32ec79` (`b221-bc76948`): Stage 6–8 **PASS** (`1024x600 BAD_PIXELS=0`), Faza 2 **PASS**, ale `nano-home` -> `CPU_SAFE` (`FAIL_PHASE=wait`).
- Ostatnia zmiana: `current/payload/module/pd10-sgx-stage6.h` + aktualizacja asercji w `test-sgx-policy.py`.
- Oczekiwane na urzadzeniu: `sgx-shaders.txt` z `RGB565=PASS BATCH_QUADS=3 BAD_PIXELS=0` oraz `sgx-nano-home.txt` z `RENDERER=GPU_RASTER` lub `GPU_HYBRID` (`FRAMES>=1`) zamiast `CPU_SAFE`.
- Nastepny krok: zbudować obraz ARM, uruchomić na PD10 i zweryfikować `sgx-nano-home.txt`, `sgx-shaders.txt` i `sgx-recovery.txt`.
