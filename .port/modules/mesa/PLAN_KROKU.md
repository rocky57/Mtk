# PLAN KROKU: mesa (Stage 4B.3 — bezwarunkowe wywołanie sgxws_powervr_sgx_dev_create w sgx_frame.c)

## Obserwacja (`boot-77ab4964/mesa-probe.txt`, `b297-7670a8f`)
- Nadal `MESA: error: sgx: no SGX kernel driver on fd 5 (pd10-sgx): -19` i brak `[sgx_pd10] open ...`.
- Regex `strcmp(..., "powervr[-_]sgx|pvr")` w `build-mesa.sh` nie trafił w warunek w `sgx_frame.c`.

## Plan 1 małego kroku
1. W `current/payload/mesa/build-mesa.sh` w skrypcie Pythona dla `sgx_frame.c`:
   - Zamiast zgadywać nazwę w `strcmp`, w funkcji `sgxws_dev_create` znaleźć wywołanie `mesa_loge("sgx: no SGX kernel driver on fd %d (%s): %d", ...)` (lub `return NULL;` zaraz po nim) i jeśli nie było jeszcze naszego patcha, przed tym komunikatem błędu wstawić próbę `if (sgxws_powervr_sgx_dev_create(fd, opts, &d) == 0) return d;` (używając dokładnych nazw zmiennych z `sgxws_dev_create`).
