# Plan kroku: mesa (SGX531, Linux 5.19)

- **Log sprzętowy**: `boot-5a786ffa` (`b343-bd97dae`, `RUNTIME_REVISION=v32.21`)
- **Kamień milowy**:
  `MESA_SMOKE=PASS PLATFORM=gbm EGL=1.4 VENDOR="Mesa" RENDERER="PowerVR SGX530 (ISP counters)" VERSION="OpenGL ES 2.0 Mesa 26.2.5" CLEAR_RGB=0000ff` (`kick seq=1 ta=0 rt=6 rc=0`).
- **Hipoteza**: W `nano-home` (`home.txt`) `mesa_gl_init()` przechodzi `gbm_ok`, `egl_init_ok`, `cfg_ok ncfg=1` i `surf_ok`, a potem zatrzymuje się cicho w `eglCreateContext()` (brak `step=ctx_ok`) — prawdopodobnie przez brak `eglBindAPI(EGL_OPENGL_ES_API)` albo niezgodny `ctx_attr` / rozmiar `width x height` względem `pd10-mesa-smoke`.
- **Zakres**:
  - `current/payload/home/mesa-gl.h` (`mesa_gl_init`)
- **Zmiana (1 mały krok)**:
  - Dodać wywołanie `eglBindAPI(0x30A0 /* EGL_OPENGL_ES_API */)` przed `eglCreateContext()` (jeśli brak) oraz `eglGetError()` i log `w=%d h=%d err=0x%x` przy błędzie lub powrocie z `eglCreateContext()` / `eglCreateWindowSurface()`.
- **Weryfikacja**:
  - Na hoście: `python3 current/payload/home/test-sgx-ui.py`.
  - Na urządzeniu: w `home.txt` przejście za `step=surf_ok` do `step=ctx_ok`, `step=winsurf_ok`, `step=egl_current_ok` oraz `RENDERER=MESA_GLES2` w `sgx-nano-home.txt`.
