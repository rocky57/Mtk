# PLAN_KROKU — mesa (SGX531 secondary attributes `sa[9..12]`)

## Hipoteza
`sa_secondary()` w `build-mesa.sh` (b462/b464) pominęło obowiązkowy prolog `phas.i #0, #0 [wait=7]` (`0x00000000, 0xfa440700`) i epilog `nop [end]` (`0x00000000, 0xf8040140`) wymagane przez każdy pixel secondary USSE na SGX530/531 (`sgx_frame.c:3353`, `sgx_fixed.c:100`, `sgx_frame530.c:222`), a w b464 użyło błędnego banku `sa` (`0xfca00003`) zamiast `pa` (`0xfca00002`, który w secondary mapuje się na `sa` w primary wg `sgx_fixed.c:96-98`).

## Zakres
1. `current/payload/mesa/build-mesa.sh` (patch `sgx_frame530.c`: `sa_secondary()`):
   - Dodać prolog `phas.i #0, #0 [wait=7]` (`0x00000000, 0xfa440700`), `limm pa[base+i], #v [skipinv]` (`0xfca00002u`) i epilog `nop [end]` (`0x00000000, 0xf8040140`), `sgxws_usse_upload(..., cnt + 2, ...)`.
   - Dodać opcjonalny przełącznik `SGX_SA_MODE` (tylko diagnostyka, domyślnie `0`): `1`=bank `sa` (`0xfca00003u`), `2`=`p[1]=0`, `3`=`pds_put` z `rows=3` (jak stock `PD10_SGX_PDS_SECONDARY`).
2. `current/payload/home/mesa-gl.h` (`mesa_gl_verify_rendering()`):
   - Jeśli domyślny `fsc` (`mode=0`) nadal da `ff00ff` / `!=` oczekiwany kolor, wykonać 3 niezależne próby `fsc` dla `SGX_SA_MODE=1..3` (z `glClear` przed każdą) i zalogować `[mesa-gl] sa-matrix m1=... m2=... m3=...`.

## Weryfikacja
- Lokalnie: `bash -n current/payload/mesa/build-mesa.sh`, dry-run patcha na `sgx_frame530.c`, `python3 tools/pd10-quality.py`.
- Na sprzęcie (1 boot): `[mesa-gl] verify ... grad=...(1) fsc=!(ff00ff) fsu=!(00ff00) ok=1` w `home.txt` i `GPU_UI=1 DIRECT_KMS=1` w `sgx-nano-home.txt` (lub w razie failu jednoznaczny wynik `sa-matrix`).
