# Plan 1 kroku (3w1): sgx_ta — pełny setup VDM + TE + DPM z sgx531defs.h i sgx-ta.h
- Hipoteza: `sgx-ta.h` (`ta_check64` / `te[8]` / `ta_freelist`) pasuje 1:1 do `sgx531defs.h`: `0x0204..0x0218`, `0x0238`, `0x023C` oraz `EUR_CR_DPM_TA_*` (`0x0600..0x0634`). W `pd10_sgx_ioctl_ta_submit()` brakowało zaprogramowania bloków **TE** (`0x0204..0x0220`), **MTE** (`0x023C`) i **DPM** (`0x0600..0x0634`), przez co TA po `VDM_START` (`0x0200`) nie miało tablicy stron, free-listy ani buforów wyjściowych region headers / TPC.
- Zakres: `current/payload/module/pd10-sgx-probe.c` (`pd10_sgx_ioctl_ta_submit`).
- Zmiana (wszystkie 3 kroki w 1 buildzie):
  1. **DPM (`0x0600..0x0634`):** `0x0600=0x0618=bo_va`, `0x0604=0x061C=(799U<<16)|32U`, `0x0620=291U` (`768-477`), `0x0628=784U` (`768+16`), `0x062C=bo_va+0x1b000U`, `0x0634=bo_va+0x1c000U`.
  2. **TE / MTE / VDM (`0x0204..0x023C`):** `0x0204=0`, `0x0208=0x80402003U`, `0x020C=0x00402003U`, `0x0210=0x3003U`, `0x0214=1`, `0x0218=0x00400000U` (`COMPLETEONTERMINATE`), `0x021C=bo_va+0x1d000U` (`PSGREGION`), `0x0220=bo_va+0x1e000U` (`TPC`), `0x0238=bo_va+0x10100U` (`VDM_CTRL_STREAM_BASE`), `0x023C=0xa2U` (`MTE_CTRL`).
  3. **Sprzątanie i diagnostyka:** wyzerować te rejestry po ioctl i zalogować `DPM_STAT` (`0x0700/0x0724/0x0734`) + `TE_TPC` (`0x021C/0x0220/0x0238`) po `TA_KICK`, bez zmian w Stage 6–9 (`HOST_BINNING`).
- Weryfikacja: host `python3 current/payload/module/test-sgx-policy.py`; na PD10 w `sgx-ta.txt` / `sgx-stage6.txt` sprawdzić zniknięcie `BIF=0000c020/00000000`, `EVENT_STATUS`, `TA_IRQ=1` i `DPM_STAT` (bez regresji Stage 6–9).
