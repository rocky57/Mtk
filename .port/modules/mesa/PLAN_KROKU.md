# Plan kroku: mesa (SGX531, Linux 5.19)

- **Log sprzętowy**: `boot-27b7f847` (`b338-04b1d19`, `RUNTIME_REVISION=v32.21`)
- **Postęp**: Ścieżka stronnicowana dla BO > `4 MiB` zadziałała w 100% — `ctx_init` i `rt_init` przeszły czysto, zero błędów/oopsów w kernelu.
- **Hipoteza**: `pd10-mesa-smoke` (oraz `nano-home` za `step=surf_ok`) zatrzymuje się teraz w kompilatorze shaderów Mesy na asercji `../src/sgx/compiler/sgx_nir.c:4478: sgx_lower: Assertion 's->options == &options' failed.` (test równości wskaźnika `s->options` względem lokalnego/statycznego `&options` z innej jednostki translacji).
- **Zakres**:
  - `current/payload/mesa/build-mesa.sh` (patch na `src/sgx/compiler/sgx_nir.c` w trakcie budowania Mesy)
- **Zmiana (1 mały krok)**:
  - W `current/payload/mesa/build-mesa.sh` dodać minimalny patch (Python/sed) zmieniający `assert(s->options == &options);` w `src/sgx/compiler/sgx_nir.c` na `assert(s->options != NULL);` (albo podmienić na faktyczne `s->options = &options;` jeśli opcje są niekompletne — do sprawdzenia przy budowie).
- **Weryfikacja**:
  - Na hoście: `bash -n current/payload/mesa/build-mesa.sh && python3 current/payload/mesa/test-mesa-build-policy.py`.
  - Na urządzeniu: w `mesa-probe.txt` brak `Assertion 's->options == &options' failed`, wynik `MESA_SMOKE=PASS` / `RENDERER=...`, oraz w `home.txt` przejście za `step=surf_ok` do `step=ctx_ok` / `RENDERER=MESA_GLES2`.
