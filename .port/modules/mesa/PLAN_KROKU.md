# Plan kroku: mesa (SGX531, Linux 5.19)

- **Log sprzętowy**: `boot-6df1d911` (`b346-4505a38`, `RUNTIME_REVISION=v32.21`)
- **Stan**: `pd10-mesa-smoke` **`MESA_SMOKE=PASS CLEAR_RGB=0000ff`**. W `home.txt` dalej `[mesa-gl] step=ctx_enter w=1024 h=600` -> `[nano-home] mesa_sig=11` (`SIGSEGV`) mimo wyrównania `cfg_attr`, kolejności `eglCreateContext` i `XR24` / `GBM_BO_USE_RENDERING`.
- **Hipoteza**: Różnica między `pd10-mesa-smoke.c` a `mesa-gl.h` to m.in. flagi `dlopen` (`RTLD_LAZY` vs `RTLD_NOW | RTLD_LOCAL`). Dodatkowo przy `SIGSEGV` nie mamy jeszcze adresu błędu (`si_addr`) ani `backrace`/`dladdr`, żeby od razu wskazać konkretną funkcję w Mesie.
- **Zakres**:
  - `current/payload/home/mesa-gl.h` (`dlopen` flags)
  - `current/payload/home/sgx-present.h` (`sgx_child_sig` -> `SA_SIGINFO` z `si_addr` i `pc`)
- **Zmiana (1 mały krok)**:
  - W `mesa-gl.h` zmienić `dlopen(..., RTLD_LAZY)` na `RTLD_NOW | RTLD_LOCAL` (identycznie jak w działającym `pd10-mesa-smoke.c`).
  - W `sgx-present.h` zamienić `signal(...)` w `sgx_compositor()` na `sigaction(..., SA_SIGINFO)` i wypisać `[nano-home] mesa_sig=%d addr=%p`.
- **Weryfikacja**:
  - Na hoście: `python3 current/payload/home/test-sgx-ui.py`.
  - Na urządzeniu: w `home.txt` brak `mesa_sig=11` i `RENDERER=MESA_GLES2` (albo dokładny `addr=` przy `SIGSEGV`).
