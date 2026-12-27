# PLAN KROKU: mesa (Stage 4B.3 — brakujące ta.version i r3d.version w pd10-sgx-probe.c)

## Obserwacja (`boot-207e2293/mesa-probe.txt`, `b307-623edca`)
- `[sgx_pd10] kick seq=2 ta=4 rt=16 64x64 rc=-22 fence=0`.
- Analiza `current/payload/module/pd10-sgx-probe.c:2581-2605`: `pd10_sgx_ioctl_submit_job()` wywołuje `pd10_sgx_ioctl_ta_submit()` i `pd10_sgx_ioctl_render3d()` z `ta.version = 0` i `r3d.version = 0` (brak `= PD10_SGX_ABI`), przez co oba zwracają `-EINVAL` (`-22`).

## Plan 1 małego kroku
1. W `current/payload/module/pd10-sgx-probe.c` ustawić:
   - `ta.version = PD10_SGX_ABI;` w linii 2581,
   - `r3d.version = PD10_SGX_ABI;` w linii 2598.
