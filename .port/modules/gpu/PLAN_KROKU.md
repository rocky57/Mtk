# Plan kroku — gpu (UKOŃCZONE w b230-3a64d75)
- Wynik: W `boot-633cc094` (`b230-3a64d75`) **cały stos SGX531 przeszedł w 100% na sprzęcie**:
  - `STAGE6=PASS`, `STAGE7=PASS`, `DYNAMIC_TRIANGLES=PASS`, `GPU_TEXTURE=PASS`, `GPU_BLEND=PASS`, `STAGE8=PASS`, `GPU_FULLSCREEN=PASS`.
  - `sgx_ta`: `TA_SUBMIT=PASS`, `TA_3D_64x64 ERR=0 IRQ=1 BIF=00008000/00000000 BAD_PIXELS=0`.
  - `nano-home`: `RGB565=PASS BATCH_QUADS=3 BAD_PIXELS=0 GUARD_CHANGED=0`, `RENDERER=GPU_HYBRID`, `PRESENT=DPI_DMA VSYNC=3 FLIPS=1 BUFFERS=2`, `GPU_US=130371`, zero błędów w `kernel-boot.log`.
- Kolejne opcjonalne kroki:
  1. Monitorować stabilność po `FRAMES>=30` w `sgx-nano-home.txt` i `sgx-display.txt`.
  2. (Opcjonalnie) Zoptymalizować czas klatki `GPU_US=130371` (np. cache statycznych kafli / ograniczenie obiektu `dummy` / optymalizacja transferu delta).
  3. (Opcjonalnie) Dodać w `nano-home` podgląd/test 3D lub przejść do kolejnego modułu sprzętowego PD10 (`gps`, `3g`, `audio` itp.).
