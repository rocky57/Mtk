# Plan kroku — sgx_ta (przełom: POOL_NZ=54! Utrwalenie fixa w sgx-ta.h i posprzątanie macierzy)
- Hipoteza (POTWIERDZONA): W `boot-9a32ec79` (`b221-bc76948`) wariant `STOCK64` zadziałał w 100%: `POOL_NZ=54`, `SCAN_NZ=130`, `dpm700=031f0022`, `dpm724=00020002/00010001`, `mte_sig=c05eb34f/74cad9cb`, `te_sig=9af27727/e54f5c20`, 16 poprawnych nagłówków `01d000..01d0b4`.
- Zakres:
  1. `current/payload/gpu/sgx-ta.h`: utrwalić `ep[4] = ((cols - 1) << 16) | (rows - 1)` (`0x00030003` dla `64x64`), `s[7] = 0x04001000` (`VTXSIZE=4`), `s[9] = s[10] = 0`.
  2. `current/payload/gpu/pd10-sgx-test.c`: usunąć tymczasową macierz `TA_MATRIX` (`ta_matrix_run`, `ta_mut_*`), zostawiając czysty `TA_SUBMIT` z `sgx-ta.h`.
  3. `current/payload/gpu/test-ta64.c`: zaktualizować asercję `te[3]` / `ep[4]` jeśli sprawdza `ep[4]`.
- Weryfikacja (host): `cc -Wall -Wextra -Werror -fsyntax-only`, `test-sgx-policy.py`, `test-renderer.py`, `git diff --check`.
- Weryfikacja (PD10): `TA_OUT POOL_NONZERO=54/786432` bezpośrednio w głównym `TA_SUBMIT=PASS` (bez macierzy). Następny krok po tym: spięcie `TE_PSGREGION_BASE` z `ISP_RGN_BASE` (Stage 6–8 `TA -> 3D -> PBE`).
