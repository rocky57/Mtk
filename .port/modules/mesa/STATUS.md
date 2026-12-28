# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-e9246dc4`, `b347-0f3f3f3`)**: `pd10-mesa-smoke` **`MESA_SMOKE=PASS CLEAR_RGB=0000ff`**. `nano-home` daje `mesa_sig=11 addr=0x4` wewnątrz `eglCreateContext()` przed `pd10_ctx_init()`.
- **Zmieniono**:
  - `current/payload/home/sgx-present.h`: rozszerzono `sgx_child_sig()` pod `#if defined(__arm__)` o `arm_pc`, `arm_lr` i `dladdr()`.
- **Oczekiwane na urządzeniu**: dokładny symbol/biblioteka/offset dla `addr=0x4` w `home.txt`.
- **Następny krok**: build CI/OTA i sprawdzenie `home.txt`.
