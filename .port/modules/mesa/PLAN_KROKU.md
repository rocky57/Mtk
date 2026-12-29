# Plan kroku: mesa (fix 100% CPU przez SDIO udelay(100) + fix kolejności glReadPixels w pd10-mesa-mini)

- **Log sprzętowy (`boot-83043da0`, `b365-16e1ce0`)**:
  - **Mesa 26.2.5 działa super szybko i czysto**: `sgx-nano-home.txt` → **`GPU_US=56678` (56 ms/klatkę `1024x600`), `GPU_PCT=4%`**, `MESA_SMOKE=PASS CLEAR_RGB=00ff40`, `MINI_MESA=PASS frames=16`.
  - **Dlaczego UI nadal lagowało (`CPU_BUSY_PCT=100.0`, `load=3.53` od 45 s)?** To **NIE była Mesa**, tylko `pd10-extra-mmc.c:744-746`: router wysyła beacon Wi-Fi co 100 ms (CMD53 odświeża `sdio_last_xfer`), więc okno `200 ms` jest **zawsze aktywne**, a w nim `pd10_sdio_poll_fn` kręci w kółko **`udelay(100)`** (busy-wait 100% jedynego rdzenia CPU w kernelu!).
  - **Dlaczego `pd10-mesa-mini` pokazało czarny ekran (`px0=000000`) i `1.51 FPS`?** W `pd10-mesa-mini.c:107-110` wywołano `mesa_gl_end_frame()` (`eglSwapBuffers()`) **przed** `glReadPixels()`, więc `glReadPixels()` czytało nowy, pusty (czarny) backbuffer!
- **Zakres**:
  - `current/payload/module/pd10-extra-mmc.c` (`pd10_sdio_poll_fn:744-750`)
  - `current/payload/home/pd10-mesa-mini.c` (`glReadPixels` przed `mesa_gl_end_frame`, plus 512x300→2x blit dla wysokiej płynności)
- **Zmiana (1 krok)**:
  1. W `pd10-extra-mmc.c:745`: zamienić busy-wait `udelay(100); cond_resched();` na prawdziwe uśpienie `usleep_range(500, 1000);` (oraz `usleep_range(4000, 8000);` poza oknem 200 ms) — natychmiast zbije `CPU_BUSY_PCT` ze 100% do ~5–15% przy zachowaniu transferu Wi-Fi.
  2. W `pd10-mesa-mini.c`: przenieść `glReadPixels()` **przed** `mesa_gl_end_frame()` (z `glFinish()`), renderować w `512x300` z szybkim 2× blitem RGB565 na pełny ekran `1024x600`, żeby `px0 != 000000` i skaczący buddy był wyraźnie widoczny i płynny.
- **Weryfikacja**: Host (`test-storage.py`, `test-sgx-ui.py`, `git diff --check`); PD10: `CPU_BUSY_PCT < 25%` w `power-samples.txt` i w pasku górnym, płynny pasek górny, `MINI_MESA=PASS px0!=000000 fps>=10` w `mesa-mini.txt`.
