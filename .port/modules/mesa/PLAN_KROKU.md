# PLAN KROKU: mesa (Stage 4B.3 — obsługa SGX531 0x01160000 rev 0x00010100 w sgx_core.c)

## Obserwacja (`boot-08ff28e4/mesa-probe.txt`, `b300-0ca2667`)
- `[sgx_pd10] open fd=5 get_param rc=0 core=0x01160000 rev=0x00010100` — `sgx_frame.c` poprawnie wywołuje `sgxws_powervr_sgx_dev_create()` i idzie dalej!
- Następny krok w `sgxws_dev_create()` odpada z komunikatem:
  `MESA: error: sgx: SGX core id 0x1160000 revision 0x10100 has no description (sgx_core.c)`

## Plan 1 małego kroku
1. W `current/payload/mesa/build-mesa.sh` (obok patcha `sgx_frame.c`) załatać `src/sgx/common/sgx_core.c`:
   - W funkcji wyszukującej `struct sgx_core` (tam gdzie jest `"has no description (sgx_core.c)"` lub `sgx_core_find`), jeśli `core_id == 0x01160000`, zwrócić pierwszy opis SGX530/531 z tablicy (lub zignorować różnicę rewizji dla `0x01160000`).
   - Dodać `sys.exit(1)` w CI, jeśli patch `sgx_core.c` nie trafi.
