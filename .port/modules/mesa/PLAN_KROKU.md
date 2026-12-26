# PLAN KROKU: mesa (Stage 4B.3 — diagnoza i wymuszenie sgxws_powervr_sgx_dev_create w sgx_frame.c)

## Obserwacja (`boot-7e65fb6d/mesa-probe.txt`, `b296-ddd1b61`)
- Nadal `MESA: error: sgx: no SGX kernel driver on fd 5 (pd10-sgx): -19` i brak `[sgx_pd10] open ...`.
- Regex `strcmp(..., "powervr[-_]sgx")` w `build-mesa.sh` nie zmodyfikował `sgx_frame.c` (prawdopodobnie `sgx_frame.c` iteruje po tablicy lub sprawdza nazwę inaczej).

## Plan 1 małego kroku
1. W `current/payload/mesa/build-mesa.sh` przy patchowaniu `sgx_frame.c`:
   - Wypisać w logu CI kontekst wokół `"no SGX kernel driver on fd"` (żeby w razie czego było widać kod w logu CI).
   - Zamiast samego `strcmp("powervr_sgx")`, zamienić też wywołanie/warunek w pętli `sgxws_dev_create` lub dodać `if (rc == -ENODEV) rc = sgxws_powervr_sgx_dev_create(fd, opts, &d);` (dopasowując nazwę zmiennej z linii `sgxws_powervr_sgx_dev_create`) i **wymusić błąd buildu**, jeśli `sgx_frame.c` nie zostało zmodyfikowane.
