# Plan kroku: mesa (SGX531, Linux 5.19)

- **Log sprzętowy**: `boot-e9246dc4` (`b347-0f3f3f3`, `RUNTIME_REVISION=v32.21`)
- **Odkrycie**: `[nano-home] mesa_sig=11 addr=0x4` — czysty **NULL pointer dereference (`NULL + 4`)** wewnątrz `eglCreateContext()`, zanim w ogóle dojdzie do `pd10_ctx_init()`.
- **Hipoteza**: Bez dokładnego adresu instrukcji (`arm_pc`) i `dladdr()` nie da się jednoznacznie wskazać, która struktura w `libEGL.so.1` / `sgx_dri.so` ma `NULL` (zwłaszcza że `pd10-mesa-smoke` z tymi samymi parametrami działa i daje `MESA_SMOKE=PASS CLEAR_RGB=0000ff`).
- **Zakres**:
  - `current/payload/home/sgx-present.h` (`sgx_child_sig`)
- **Zmiana (1 mały krok)**:
  - W `sgx_child_sig()` pod `#if defined(__arm__)` odczytać `arm_pc` i `arm_lr` z `ucontext_t`, wywołać `dladdr()` i wypisać `[nano-home] mesa_sig=%d addr=%p pc=%p (%s+%#lx %s) lr=%p` (bezpieczny fallback na hoście).
- **Weryfikacja**:
  - Na hoście: `python3 current/payload/home/test-sgx-ui.py`.
  - Na urządzeniu: w `home.txt` dostać dokładną bibliotekę, funkcję i offset dla `addr=0x4`.
