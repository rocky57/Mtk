# Plan kroku — sgx_ta (po macierzy boot-cecedbf7 / b215-0a67791)
- Hipoteza (PRZEŁOM): macierz udowodniła 3 fakty naraz:
  1. `VP_ADDR_ZERO` (`BIF=0000c002/00000000`) i `VP_ADDR_SHR4` (`BIF=0000c002/00041000`) — `vp[0]` (`0x00411000`) jest **100% poprawnym adresem DMA** czytanym przez `TA_VERTEX_PDS`.
  2. `VTX_EMIT_ALT` (`0xfb2f4000`) zawiesił się (`ERR=110 mte_sig=00181611 te_sig=0`) — oryginalne `EMIT` (`0xa0200000, 0xfb275000`) się wykonuje.
  3. **`VTX_NO_MOV` (usunięte `MOV`), `VTX_LIMM_32`, `VTX_SRC_PA1`/`SA0`/`C0` i `BASE` dały identyczne `mte_sig=01816213 te_sig=94458f17`!** To znaczy, że `EMIT` wysyła wierzchołek niezależnie od `MOV` — podejrzanym jest **maska/format wyjść w `TA_STATE_DATA` (`s[0..10]`)** albo **liczba słów/flagi w `vertex[2]` (`0xa0200000`)**.
- Zakres/plik/funkcja: `current/payload/gpu/pd10-sgx-test.c` (`ta_matrix_run` / `prepare_ta`, sam userspace — 0 zmian w kernelu).
- Niezależna macierz 11 testów (reset `TA_POOL` przed każdym):
  - `BASE` (referencja: `01816213`/`94458f17`).
  - `S0_0000`, `S0_94C1`, `S0_D4C0` (bity stanu `s[0]` kontrolujące format/culling).
  - `S1_0`, `S7_0`, `S8_0`, `S9_0`, `S10_0` (które pole `TA_STATE_DATA` faktycznie wpływa na `mte_sig`/`te_sig`/`bbox`).
  - `EMIT_W1` (`0xa0200080`), `EMIT_W4` (`0xa0200200`) — liczba słów w `vertex[2]`.
- Weryfikacja (host): `cc -Wall -Wextra -Werror -Wno-unused-function -fsyntax-only`, `test-sgx-policy.py`, `git diff --check`.
- Weryfikacja (PD10): sprawdzić w `sgx-ta.txt` i `kernel-boot.log`, które pole `s[]` / `EMIT` zmienia `mte_sig`/`te_sig`/`bbox`/`POOL_NZ`.
