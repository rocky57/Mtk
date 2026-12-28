# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-4f736ae7`, `b345-7d82b1d`)**: `pd10-mesa-smoke` **`MESA_SMOKE=PASS CLEAR_RGB=0000ff`**. `nano-home` wywalał się sygnałem **`mesa_sig=11` (`SIGSEGV`)** w `eglCreateContext()` przed `pd10_ctx_init()`.
- **Zmieniono**:
  - `current/payload/home/mesa-gl.h`: wyrównano `mesa_gl_init()` do działającego `pd10-mesa-smoke.c` (minimalne `cfg_attr`, `eglCreateContext` przed `gbm_surface_create`, `GBM_FORMAT_XRGB8888` + `GBM_BO_USE_RENDERING`).
- **Oczekiwane na urządzeniu**: brak `mesa_sig=11`, pojawienie się `[sgx_pd10] ctx_init`, `step=ctx_ok`, `step=egl_current_ok` w `home.txt` i `RENDERER=MESA_GLES2` w `sgx-nano-home.txt`.
- **Następny krok**: build CI/OTA i sprawdzenie `home.txt` / `sgx-nano-home.txt`.
