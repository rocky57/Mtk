# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-83043da0`, `b365-16e1ce0`)**:
  - **`MESA_SMOKE=PASS CLEAR_RGB=00ff40`**, **`GPU_US=56678` (56 ms/klatkę `1024x600`, `GPU_PCT=4%`)**, **`MINI_MESA=PASS frames=16`** (animacja buddy'ego już widoczna na ekranie, ale `1.51 FPS` i `px0=000000`, bo `glReadPixels` było po `eglSwapBuffers`, a całe UI lagowało przez `CPU_BUSY_PCT=100.0`).
  - Przyczyna 100% CPU: w `pd10-extra-mmc.c:745` kthread `pd10_sdio_poll_fn` robił busy-wait **`udelay(100)`** przez 100% czasu (beacon Wi-Fi co 100 ms stale odświeżał okno 200 ms).
- **Zmieniono**:
  - `current/payload/module/pd10-extra-mmc.c`: zamieniono busy-wait `udelay(100)` na prawdziwe uśpienie `usleep_range(500, 1000)` / `usleep_range(4000, 8000)` (zdejmuje ~90% obciążenia CPU z jądra!).
  - `current/payload/home/pd10-mesa-mini.c`: przeniesiono `glReadPixels()` przed `mesa_gl_end_frame()` i przełączono na `512x300` z szybkim 2× blitem RGB565 na pełny ekran `1024x600` (4× mniej kafelków i pikseli → płynna animacja).
- **Oczekiwane na urządzeniu**: spadek `CPU_BUSY_PCT` ze 100% do ~10–20%, płynne menu i pasek górny, oraz płynna animacja buddy'ego w `DEMO MESA 10s` (`px0 != 000000`, `fps >= 10`).
- **Następny krok**: build CI → aktualizacja przez **`PEŁNY SYSTEM (BOOT+SYS)`** (wymagane, bo zmieniono moduł kernela `pd10-extra-mmc.ko`!) → weryfikacja płynności i `mesa-mini.txt`.
