# Plan kroku — sgx_ta (test kandydatów MTE_CTRL / vp[9] / ep[4] po udanym TA_DPM_LOAD)
- Hipoteza: `TA_DPM_LOAD` działa (`fl_ta=1 fl_3d=2 clr=100240 tpc=800 dpm700=031f0020 dms=08208200`), ale `mte_sig[1]=0`, `dpm72c=0`, `bbox=01ff/01ff`. Trzy konkretne różnice względem stocka (`libGLESv2_mtk.so` / `sgx530-ta-state-cleanroom.md`) mogą blokować wyjście MTE->TE:
  1. `EUR_CR_MTE_CTRL` (`0x023c`): obecnie `0x000000a2` (brak bitu 8 `NUM_PARTITIONS` -> `0x000001a2`).
  2. `vp[9]` w `sgx-ta.h:149`: obecnie `0x2f032343` zamiast stockowego `0x2f032143` (`libGLESv2_mtk.so` `0x363f0`).
  3. `ep[4]` w `sgx-ta.h` (`0x00030003` vs `0x00003003`) + pre-terminate update `{0x800, 0}` przed `TERMINATE`.
- Zakres: `current/payload/gpu/pd10-sgx-test.c` (macierz 4 testów w 1 boocie: `BASE`, `VP9_STOCK`, `EP4_PRETERM`, `ALL_FIXES`) + opcjonalnie `0x023c=0x1a2` w `current/payload/module/pd10-sgx-probe.c` (lub w `ta_submit` jako domyślna wartość).
- Weryfikacja (host): `cc -Wall -Wextra -Werror -Wno-unused-function -fsyntax-only`, `test-sgx-policy.py`, `git diff --check`.
- Weryfikacja (PD10): sprawdzić w `sgx-ta.txt` i `kernel-boot.log`, który wariant rusza `dpm724/72c != 0`, `bbox != 01ff/01ff`, `mte_sig[1] != 0` i `POOL_NZ > 0`.
