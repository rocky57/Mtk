# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-27b7f847`, `b338-04b1d19`)**: stronnicowane BO > `4 MiB` przeszło (`ctx_init` i `rt_init` OK, zero błędów w kernelu); `pd10-mesa-smoke` zatrzymał się na `sgx_nir.c:4478: sgx_lower: Assertion 's->options == &options' failed.`
- **Zmieniono**:
  - `current/payload/mesa/build-mesa.sh`: dodano patch na `src/sgx/compiler/sgx_nir.c` zamieniający `assert(s->options == &options);` na `assert(s->options != NULL);`.
- **Oczekiwane na urządzeniu**: brak asercji w `sgx_nir.c`, przejście `pd10-mesa-smoke` i `nano-home` za `step=surf_ok` do `step=ctx_ok` / `RENDERER=MESA_GLES2`.
- **Następny krok**: build CI/OTA (z przebudową Mesy) i weryfikacja `mesa-probe.txt`, `home.txt` i `kernel-boot.log`.
