# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-7fbc3710`, `b351-c716b0a`)**: `pd10-mesa-smoke` **`MESA_SMOKE=PASS CLEAR_RGB=0000ff`**. `nano-home` dawał identyczny `mesa_sig=11 addr=0x4` w `libgallium-26.2.5.so + 0x2c3858`, bo był linkowany z **`-static`** (konflikt `libc`/TLS przy `dlopen()` na dynamicznej Mesie).
- **Zmieniono**:
  - `current/payload/rebuild.sh`: usunięto `-static` dla `nano-home`, dodano `-ldl -Wl,-rpath,/lib/pd10-mesa`.
- **Oczekiwane na urządzeniu**: brak `mesa_sig=11`, pojawienie się `libGL: ...`, `[sgx_pd10] ctx_init`, `step=ctx_ok`, `step=egl_current_ok` w `home.txt` i `RENDERER=MESA_GLES2` w `sgx-nano-home.txt`.
- **Następny krok**: build CI/OTA i sprawdzenie `home.txt` / `sgx-nano-home.txt`.
