# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-6df1d911`, `b346-4505a38`)**: `pd10-mesa-smoke` **`MESA_SMOKE=PASS CLEAR_RGB=0000ff`**. `nano-home` dalej daje `mesa_sig=11` w `eglCreateContext()`.
- **Zmieniono**:
  - `current/payload/home/mesa-gl.h`: `dlopen` zmienione z `RTLD_LAZY` na `RTLD_NOW | RTLD_LOCAL`.
  - `current/payload/home/sgx-present.h`: `sgx_child_sig` zmienione na `sigaction(..., SA_SIGINFO)` z wypisaniem `addr=%p` (`si_addr`).
- **Oczekiwane na urządzeniu**: brak `mesa_sig=11` i `RENDERER=MESA_GLES2` (albo dokładny `addr=` przy `SIGSEGV`).
- **Następny krok**: build CI/OTA i sprawdzenie `home.txt` / `sgx-nano-home.txt`.
