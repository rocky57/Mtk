# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-2ad4eb59`, `b350-7f04139`)**: `pd10-mesa-smoke` **`MESA_SMOKE=PASS CLEAR_RGB=0000ff`**. `nano-home` daje `mesa_sig=11 addr=0x4` w `/lib/pd10-mesa/libgallium-26.2.5.so + 0x2c3858`.
- **Zmieniono**:
  - `current/payload/home/sgx-present.h`: przeniesiono `mesa_gl_init(W, H)` **przed** `sgx_open_pipe(&p)` w `sgx_compositor()`.
- **Oczekiwane na urządzeniu**: brak `mesa_sig=11`, pojawienie się `[sgx_pd10] ctx_init`, `step=ctx_ok`, `step=egl_current_ok` w `home.txt` i `RENDERER=MESA_GLES2` w `sgx-nano-home.txt`.
- **Następny krok**: build CI/OTA i sprawdzenie `home.txt` / `sgx-nano-home.txt`.
