# Plan kroku: mesa (SGX531, Linux 5.19)

- **Log sprzętowy**: `boot-1e0532b9` (`b349-58708ee`, `RUNTIME_REVISION=v32.21`)
- **Stan**: `pd10-mesa-smoke` **`MESA_SMOKE=PASS CLEAR_RGB=0000ff`**. `nano-home` daje **`mesa_sig=11 addr=0x4 pc=0xb607a858 lr=0xb607a855`** wewnątrz `eglCreateContext()`.
- **Hipoteza**: Awaria `addr=0x4` w `eglCreateContext()` to NULL pointer dereference w jednej z załadowanych bibliotek (`.so`) tuż po `step=ctx_enter`. Sama wartość `pc=0xb607a858` bez bazy mapowania z `/proc/self/maps` nie mówi jeszcze, która to biblioteka i offset.
- **Zakres**:
  - `current/payload/home/sgx-present.h` (`sgx_child_sig`)
- **Zmiana (1 mały krok)**:
  - W `sgx_child_sig()` przeczytać `/proc/self/maps` i wypisać linię mapowania obejmującą `pc` (czysto przez `fopen`/`fgets`, bez `_GNU_SOURCE` i `dladdr`).
- **Weryfikacja**:
  - Na hoście: `python3 current/payload/home/test-sgx-ui.py`.
  - Na urządzeniu: w `home.txt` dostać nazwę `.so` oraz offset `pc - base` dla `addr=0x4`.
