# Plan Etapu 5: Renderowanie UI i widgetów `nano-home` przez Mesa (`libEGL` + `libGLESv2`)

## Cel
Przenieść kompozycję tła, kart/widgetów i tekstu w `nano-home` z CPU (`RAM -> DPI_DMA`) na **SGX531 (GLES2)**, z zachowaniem bezpiecznego fallbacku na CPU/DPI_DMA (np. w Recovery lub przy braku `renderD128`).

## Kroki implementacji

1. **Warstwa GLES2 (`current/payload/home/mesa-gl.h`)**
   - Dynamiczne ładowanie (`dlopen`) `libgbm.so.1`, `libEGL.so.1`, `libGLESv2.so.2`.
   - Inicjalizacja `gbm_create_device` (`/dev/dri/renderD128`) + `eglInitialize` + `eglCreateContext` (GLES 2.0) + `gbm_surface_create` (`800x480` / `W x H`).
   - Dwa proste programy shaderowe GLES2:
     - **Solid/Rounded Rect**: rysowanie kart, przycisków, pasków postępu i cieni jednym `glDrawArrays(GL_TRIANGLE_STRIP, ...)`.
     - **Textured Quad**: wyświetlanie tapety/zdjęcia i bufora tekstu jako tekstury `GL_RGBA` / `GL_RGB` (upload zdjęcia tylko przy zmianie slajdu, nie co klatkę!).

2. **Integracja z `sgx-present.h` i `nano-home.c`**
   - Przy starcie `nano-home` wywołuje `mesa_gl_init(W, H)`.
   - Jeśli `mesa_gl_init` zwróci sukces:
     - tło/tapeta jest wgrana raz jako tekstura `GL_TEXTURE_2D`,
     - widgety (zegar, pogoda, przyciski, karty) są rysowane przez GPU na `EGLSurface`,
     - gotowa klatka jest prezentowana przez `eglSwapBuffers` / `DPI_DMA`.
   - Jeśli `mesa_gl_init` zwróci błąd (np. Recovery): automatyczny powrót do obecnej ścieżki CPU.

3. **Weryfikacja**
   - Host: `python3 current/payload/home/test-sgx-ui.py` + `python3 current/payload/mesa/test-mesa-build-policy.py`.
   - Sprzęt (PD10 eMMC): sprawdzenie `/run/pd10/sgx-present.txt` (`RENDERER=MESA_GLES2`) oraz spadku obciążenia CPU w `nano-home`.
