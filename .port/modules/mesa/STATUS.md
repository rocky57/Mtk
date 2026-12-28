# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-adf744c7`, `b344-e94de60`)**: `pd10-mesa-smoke` nadal **`MESA_SMOKE=PASS CLEAR_RGB=0000ff`**. W `home.txt` pojawiło się `[mesa-gl] step=ctx_enter w=1024 h=600`, ale brak `[sgx_pd10] ctx_init` i brak `step=ctx_ok` (`RENDERER=CPU_SAFE`).
- **Zmieniono**:
  - `current/payload/home/sgx-present.h`: dodano `sgx_child_sig()` dla `SIGSEGV`/`SIGABRT`/`SIGILL`/`SIGBUS` w procesie potomnym `sgx_compositor()`.
- **Oczekiwane na urządzeniu**: zobaczyć dokładny `mesa_sig=<nr>` w `home.txt`, jeśli `eglCreateContext()` pada przed `pd10_ctx_init()`.
- **Następny krok**: build CI/OTA i sprawdzenie `home.txt`.
