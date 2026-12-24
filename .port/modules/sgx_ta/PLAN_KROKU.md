# Plan 1 kroku: sgx_ta (prawdziwy EUR_CR_VDM_CTRL_STREAM_BASE = 0x0238 z sgx531defs.h)
- Hipoteza: Pełny `sgx531defs.h` (112 KB) ujawnił, że `0x0218` to `EUR_CR_TE_PSG` (bit 22 `0x00400000` = `COMPLETEONTERMINATE`, stąd maskowanie `0x00410100` -> `0x00400000`), a prawdziwy **`EUR_CR_VDM_CTRL_STREAM_BASE` to `0x0238`** (maska `0x0FFFFFFCU`). W `pd10_sgx_ioctl_ta_submit()` nigdy nie zapisywaliśmy `0x0238`, więc po `VDM_START` (`0x0200`) TA czytało strumień z `0x00000000` (`BIF=0000c020/00000000`).
- Zakres: `current/payload/module/pd10-sgx-probe.c` (`pd10_sgx_ioctl_ta_submit`).
- Zmiana:
  1. Usunąć skan `TA_SCAN2` oraz błędny zapis `bo_va + 0x10100U` do `0x0218` (`EUR_CR_TE_PSG`).
  2. Zapisać `bo_va + 0x10100U` (`TA_STREAM`) do prawdziwego **`0x0238U` (`EUR_CR_VDM_CTRL_STREAM_BASE`)** przed `SGX531_TA_KICK` (z wyzerowaniem `0x0238U` po ioctl).
  3. Zalogować odczyt zwrotny `0x0238` (jest już w `TA_REGS pre`) oraz po kicku dodać `DPM_STAT` (`0x0700/0x0724/0x0734`).
- Weryfikacja: host `python3 current/payload/module/test-sgx-policy.py`; na PD10 w `sgx-stage6.txt` sprawdzić `230=.../00410100/...` i czy `BIF_INT_STAT` / `BIF_FAULT` przestaje wskazywać `0x00000000` (bez regresji Stage 6–9).
