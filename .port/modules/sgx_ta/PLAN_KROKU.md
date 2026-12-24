# Plan kroku — sgx_ta (pełna sekwencja DPM load/clear + DMS_CTRL vertex partitions)
- Hipoteza (ROOT CAUSE): porównanie 1:1 `pd10-sgx-probe.c` ze `sgx531defs.h` i specyfikacją `The1TrueJoe/powervr_sgx` (`sgx530-ta-finish-cleanroom.md` §2/§4) ujawniło **5 brakujących/błędnych kroków sprzętowych przed `VDM_START`**:
  1. Nigdy nie pulsowaliśmy `EUR_CR_DPM_TASK_TA_FREE` (`0x0684=1`) ani `EUR_CR_DPM_TASK_3D_FREE` (`0x0680=1`) z oczekiwaniem na `EVENT_STATUS2` b0/b1 — dlatego `dpm700/70c/710` zawsze były `00000000` (pusta freelist DPM!).
  2. Progi DPM były zamienione i bez bitu `POLICY`: `0x0620=N+16` (było `N-477`), `0x0624=N-477` (było `0`), `0x0614=0`, `0x0628=(N+16)|0x10000` (brakowało bitu 16!).
  3. Brakowało cleara DPM/OTPM na slocie 1: `0x0630=4 -> 5`, puls `0x0694=2`, `0x0698=2`, `0x024c=1` + wait `EVENT_STATUS` `0x00100240` (`b6|b9|b20`), oraz wait `0x800` po `TE_TPCCONTROL_CLEAR`.
  4. `EUR_CR_DMS_CTRL` (`0x0a74`) po `SOFT_RESET` nigdy nie dostawał partycji wierzchołkowych (`b25-27 = 0` zamiast `PD10_SGX_DMS_G1 | 0x08000000U`).
  5. Brakowało `EUR_CR_MTE_MULTISAMPLECTL` (`0x0250=0x88`), `MTE_WCOMPARE/WCLAMP=1e-6f` (`0x358637bd`) i `TE_PSG |= 0x01000000` (`ENABLE_CONTEXT_STATE_RESTORE`).
- Zakres: `current/payload/module/pd10-sgx-probe.c` (`pd10_sgx_ioctl_ta_submit`) + oczyszczenie `TA_MATRIX` w `current/payload/gpu/pd10-sgx-test.c` do 3 szybkich testów (`BASE`, `FLIP_IDX`, `BIG_TRI`).
- Weryfikacja (host): `cc -Wall -Wextra -Werror -Wno-unused-function -fsyntax-only`, `test-sgx-policy.py`, `git diff --check`.
- Weryfikacja (PD10): sprawdzić `TA_DPM_LOAD:` (`fl_ta`/`fl_3d`/`clr`/`tpc`, `dpm700=031f0020`), `dpm724/72c != 0`, `bbox != 01ff/01ff` i `POOL_NZ > 0`.
