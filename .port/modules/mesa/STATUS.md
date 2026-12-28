# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-1e0532b9`, `b349-58708ee`)**: `pd10-mesa-smoke` **`MESA_SMOKE=PASS CLEAR_RGB=0000ff`**. `nano-home` daje `mesa_sig=11 addr=0x4 pc=0xb607a858 lr=0xb607a855`.
- **Zmieniono**:
  - `current/payload/home/sgx-present.h`: w `sgx_child_sig()` dodano odczyt `/proc/self/maps` dla adresu `pc` (wypisuje `[nano-home] map=...`).
- **Oczekiwane na urządzeniu**: nazwa biblioteki `.so` i offset `pc - base` w `home.txt`.
- **Następny krok**: build CI/OTA i sprawdzenie `home.txt`.
