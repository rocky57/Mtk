# Plan kroku — sgx_ta (po boot-4f6d36e1 / b210-db388a3)
- Hipoteza: `EUR_CR_MTE_SCREEN` zapisał się poprawnie (`mte_scr=0003f03f`), lecz nadal `bbox=000001ff/000001ff`, `te_st=00000000`, `dpm700=0` i `POOL_NONZERO=0/786432` we wszystkich trzech testach (`screen`, `NDC`, `NDC_012`). Ponieważ wcześniej w `boot-b02cdf82` `STOP=DRAW` zostawił `pds_pc=00000000` (w przeciwieństwie do `STATE`/`FLUSH`/`END`), trzeba jednym odczytem sprzętowych sygnatur rozstrzygnąć, czy cokolwiek w ogóle dociera z `INDEX_LIST -> TA_VERTEX_PDS -> USE EMIT` do MTE/CLIP/TE.
- Zakres/plik/funkcja: `current/payload/module/pd10-sgx-probe.c` (`pd10_sgx_ioctl_ta_submit`, log `TA_REGS post:` ok. linii 1852).
- Zmiana:
  1. Dodać do `TA_REGS post:` odczyt 5 rejestrów sygnatur (tylko read-only, bez zmiany logiki):
     - `EUR_CR_MTE_SIG1` (`0x026c`), `EUR_CR_MTE_SIG2` (`0x0270`)
     - `EUR_CR_TE1` (`0x02a0`), `EUR_CR_TE2` (`0x02a4`)
     - `EUR_CR_CLIP_SIG1` (`0x0304`)
- Weryfikacja (host): `python3 current/payload/module/test-sgx-policy.py` i `git diff --check`.
- Weryfikacja (PD10): sprawdzić w `kernel-boot.log`: `mte_sig=0/0` oznacza problem przed MTE (`INDEX_LIST` / `TA_VERTEX_PDS` / `USE EMIT`); `mte_sig!=0` i `te_sig=0` oznacza odrzucenie/clipping w MTE.
