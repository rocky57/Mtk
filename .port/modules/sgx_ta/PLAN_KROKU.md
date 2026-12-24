# Plan kroku — sgx_ta (po macierzy boot-3fc02f04 / b213-42340e4)
- Hipoteza (PRZEŁOM): macierz 17 testów udowodniła, że **`TA_VERTEX_PDS` (`vp[]`) faktycznie się wykonuje** (`VP_HALT` zmienił `mte_sig: 01816213 -> 00181611`, `te_sig: 94458f17 -> 00000000`, `SCAN_NZ: 7 -> 0` przy `pds_pc=0000580c`). Natomiast zmiana `TA_VERTICES` (`screen`/`NDC`/`BIG_SCR`/`Z_ZERO`) i `TA_INDICES` (`2,1,0`/`0,1,2`/32-bit) **nie zmieniła `mte_sig` ani `te_sig` o ani 1 bit** — czyli `vp[]`/`vertex[]` emituje stałe/błędne dane zamiast wczytać wierzchołki z `TA_VERTICES` (albo `EVT_CLEAR2=0` zatruł wyniki po `NO_DRAW`).
- Dodatkowo w `pd10-sgx-probe.c:1817` znaleziono bug izolacji: `writel(0U, sgx + SGX531_EVT_CLEAR2);` nie kasuje bitu `0x10`, więc po pierwszym `NO_DRAW` (`event2=0x10`) każdy kolejny bieg w macierzy wychodził z pętli na `poll=0` (`ERR=110`).
- Zakres/pliki/funkcje:
  1. `current/payload/module/pd10-sgx-probe.c` (`pd10_sgx_ioctl_ta_submit`, linia 1817): zmienić `EVT_CLEAR2` z `0U` na `0xffffffffU`.
  2. `current/payload/gpu/pd10-sgx-test.c` (`ta_matrix_run` / `prepare_ta`): zamienić macierz na izolowane testy `vp[]` / `vertex[]` / `TA_VERTICES` (`NO_DRAW` na końcu, żeby nic nie zatruwało):
     - `BASE`, `VP_HALT`, `VP_NO_DOUTU`, `VTX_NO_EMIT` (zamiana `EMIT` na `END`),
     - `VP_CNT4` (`vp[1]=4`), `VP_STRIDE0` (`vp[2]=0`), `VP_ATTR16` (`vp[2]=16, vp[3]=16`),
     - `VTX_ALL_16` (wypełnić cały `TA_VERTICES` wzorcem `16.0f` zamiast tylko 3 wierzchołków),
     - `VTX_ALL_0` (wypełnić cały `TA_VERTICES` zerami `0.0f`),
     - `S0_90C1`, `S0_9001`, `BIG_SCR_CCW` (bez `NO_DRAW` wcześniej!).
- Weryfikacja (host): `cc -Wall -Wextra -Werror -Wno-unused-function -fsyntax-only`, `test-sgx-policy.py`, `git diff --check`.
- Weryfikacja (PD10): sprawdzić w 1 boocie, czy `ERR=0` wraca na wszystkich biegach (po fixie `EVT_CLEAR2`), oraz czy `VTX_ALL_16` vs `VTX_ALL_0` albo `VTX_NO_EMIT` zmienia `mte_sig`/`te_sig`/`bbox`/`POOL_NZ`.
