# Plan kroku — sgx_ta (3 potwierdzone błędy ze stocka: TE_MTILE 2x2, ep[4], s[7] VTXSIZE=4)
- Hipoteza: w `boot-5dc3ccb5` (`b220-849a23b`) `TA_DPM_LOAD` działa, ale TE zapisało 7 błędnych nagłówków aż do `y=111` (`01d000..01d168`), a `mte_sig[1]=0`, `dpm724/72c=0`. Porównanie 1:1 z dezasemblacją stocka ujawniło **3 konkretne niezgodności**:
  1. `TE_MTILE1/2/MTILE` (`libsrv_um.asm:110fc-11178`): dla `64x64` stock wymusza 2x2 macrotile o boku wielokrotności 4 kafli (`0x0208=0x01004004`, `0x020c=0x01004004`, `0x0214=0x10`), a nie 4x4 po 1 kaflu (`0x80402003 / 0x00402003 / 0x1`).
  2. `ep[4]` w `TA_END_PDS` (`libGLESv2_mtk.so:1b2e4`): musi być `((cols-1)<<16)|(rows-1)` = `0x00030003`, a w `sgx-ta.h:151` jest `0x00003003` (stąd wyjazd TE do `y=111`!).
  3. `TA_STATE_DATA` `s[7..10]` (`libGLESv2_mtk.so:1e1b8-1e1cc`, `87bc`): `s[7]=0x06001000` deklaruje `VTXSIZE=6` (z `glClear`), podczas gdy `vertex[]` i `ta_task` emitują 4 dwords — powinno być `s[7]=0x04001000`, `s[9]=0`, `s[10]=0`.
- Zakres:
  1. `current/payload/module/pd10-sgx-probe.c`: zmienić `0x0208=0x01004004`, `0x020c=0x01004004`, `0x0214=0x10` (i `0x023c=0x000001a2` zostaje).
  2. `current/payload/gpu/pd10-sgx-test.c`: w `ta_matrix_run` przetestować niezależnie 5 wariantów w 1 boocie (wszystkie z naprawionym `ep[4]=0x00030003`): `STOCK64` (`s[7]=0x04001000, s[8]=0x10000, s[9..10]=0`), `S8_ZERO`, `S8_40`, `VTX6_CLEAR` (`s[7]=0x06001000, s[9..10]=1`), `FLIP_IDX` (odwrócony winding na `STOCK64`).
- Weryfikacja (host): `cc -Wall -Wextra -Werror -fsyntax-only`, `test-sgx-policy.py`, `test-renderer.py`, `git diff --check`.
- Weryfikacja (PD10): sprawdzić w `sgx-ta.txt` i `kernel-boot.log`: 16 poprawnych nagłówków `01d000..01d0bc`, `dpm724/72c != 0`, `bbox != 01ff/01ff`, `mte_sig[1] != 0`, `POOL_NZ > 0`.
