# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-361c54dc`, `b363-c344225`)**: **`MESA_SMOKE=PASS CLEAR_RGB=00ff40`** (`ht_kick rc=0 irq=1 bif=00008000/00000000`) i 45 klatek `1024x600` w `nano-home` bez błędów `-22` ani `FAZA2 RECOVER`! Ale `power-samples.txt` wykazało `CPU_BUSY_PCT=100.0` (`load=3.61`) przez podwójny render `sgx_scene_run()` + 2.45 MB `mesa_gl_draw_rgb565()` na każdej klatce animacji paska/kafelka.
- **Zmieniono**:
  - `sgx-present.h` + `nano-home.c`: przy `g_mesa_gl.ready` usunięto podwójny `sgx_scene_run()` i ciężki 2.45 MB upload tekstur na CPU co klatkę; pominięto zbędne `sgx_submit_view()` w 20 ms/75 ms tikach paska i buddy'ego; dodano żywą telemetrię GPU (`mesa_renderer`, `gpu_frames`, `gpu_frame_us`, `gpu_busy_pct`).
  - `bento-ui.h`: karta GPU w pasku górnym pokazuje dynamicznie prawdziwy `glGetString(GL_RENDERER)`, żywe obciążenie **`CPU %`** (`/proc/stat`) i **`GPU %`** + czas klatki (`ms`) i licznik klatek zamiast statycznych napisów.
  - `sgx-ui.h` + `smb-upload.h` + `sgx_pd10_backend.c`: dodano przycisk `DEMO MESA 10s` (wyłączne `/dev/fb0` dla `pd10-mesa-mini`), dodano `"mesa-mini.txt"` do uploadu SMB i wyciszono spam `wait_seq`.
- **Oczekiwane na urządzeniu**: spadek `CPU_BUSY_PCT` ze 100% do normalnego poziomu, płynny pasek górny z żywymi wskaźnikami `CPU %` / `GPU %`, widoczna 10-sekundowa animacja `DEMO MESA 10s` oraz `mesa-mini.txt` na SMB.
- **Następny krok**: build CI → aktualizacja OTA **`PEŁNY SYSTEM (BOOT+SYS)`** → weryfikacja płynności UI i `mesa-mini.txt`.
