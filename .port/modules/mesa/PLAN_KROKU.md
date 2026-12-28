# Plan kroku: mesa (SGX531, Linux 5.19)

- **Log sprzętowy**: `boot-adf744c7` (`b344-e94de60`, `RUNTIME_REVISION=v32.21`)
- **Stan**: `pd10-mesa-smoke` nadal **`MESA_SMOKE=PASS CLEAR_RGB=0000ff`**. W `home.txt` pojawiło się `[mesa-gl] step=ctx_enter w=1024 h=600`, ale brak `[sgx_pd10] ctx_init` i brak `step=ctx_ok`.
- **Hipoteza**: `nano-home` nie dociera nawet do `pd10_ctx_init()` — `eglCreateContext()` blokuje się albo wywraca wątek `sgx_compositor` jeszcze przed `sgx_pd10_backend.c:ctx_init` (ew. `nano-home` wypisuje `RENDERER=CPU_SAFE` zanim `mesa_gl_init()` zdąży zakończyć `eglCreateContext()`).
- **Zakres**:
  - `current/payload/home/sgx-present.h` (`sgx_compositor` / zapis `RENDERER=`)
  - `current/payload/home/mesa-gl.h` (log przed/po `eglCreateContext` / `pthread` stack)
- **Zmiana (1 mały krok)**:
  - Sprawdzić w `sgx-present.h`, czy `RENDERER=CPU_SAFE` jest wypisywany **przed** zakończeniem `mesa_gl_init()` i zwiększyć/ustawić rozmiar stosu wątku kompozytora lub uruchomić `mesa_gl_init()` synchronicznie przed pierwszym zapisem `sgx-nano-home.txt`.
- **Weryfikacja**:
  - Na hoście: `python3 current/payload/home/test-sgx-ui.py`.
  - Na urządzeniu: w `home.txt` pojawienie się `[sgx_pd10] ctx_init` i `step=ctx_ok`, a w `sgx-nano-home.txt` `RENDERER=MESA_GLES2`.
