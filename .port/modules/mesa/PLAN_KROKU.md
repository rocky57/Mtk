# Plan kroku: mesa (SGX531, Linux 5.19)

- **Log sprzętowy**: `boot-4f736ae7` (`b345-7d82b1d`, `RUNTIME_REVISION=v32.21`)
- **Odkrycie**: `nano-home` wywala się sygnałem **`[nano-home] mesa_sig=11` (`SIGSEGV`)** wewnątrz `eglCreateContext(g_mesa_gl.egl_dpy, cfg, NULL, ctx_attr)` jeszcze przed `pd10_ctx_init()`, podczas gdy `pd10-mesa-smoke` nadal ma **`MESA_SMOKE=PASS CLEAR_RGB=0000ff`**.
- **Hipoteza**: Różnica między `mesa-gl.h` a działającym `pd10-mesa-smoke.c` (np. kolejność `eglCreateContext` / `gbm_surface_create`, `fd`, flagi `GBM_BO_USE_*`, rozmiar `1024x600` albo `egl_dpy` / `libEGL` przez `dlopen`) powoduje `SIGSEGV` w `eglCreateContext()`.
- **Zakres**:
  - `current/payload/home/mesa-gl.h` (`mesa_gl_init`)
- **Zmiana (1 mały krok)**:
  - Porównać inicjalizację GBM/EGL w `current/payload/home/mesa-gl.h` z działającym `current/payload/mesa/pd10-mesa-smoke.c` i wyrównać sekwencję (`eglCreateContext` przed `gbm_surface_create`, flagi `gbm_surface_create`, `cfg_attr`/`ctx_attr`).
- **Weryfikacja**:
  - Na hoście: `python3 current/payload/home/test-sgx-ui.py`.
  - Na urządzeniu: w `home.txt` brak `mesa_sig=11`, pojawienie się `[sgx_pd10] ctx_init`, `step=ctx_ok`, `step=egl_current_ok` oraz `RENDERER=MESA_GLES2` w `sgx-nano-home.txt`.
