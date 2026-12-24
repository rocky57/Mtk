# Plan 1 kroku: sgx_ta (po przebudzeniu VDM/TA: BIF=0000c002/0001f000, clkstat=00184ad8)
- Hipoteza: W `boot-4b668347` (`b193-8917570`) wszystkie 18 rejestrów DPM/TE/MTE/VDM przyjęło zapis, `clkstat` wzrósł z `0x00000048` do `0x00184ad8`, a błąd przesunął się z `BIF=0000c020/00000000` na **`BIF=0000c002/0001f000`** (READ fault, bit `0x0002`, adres `0x0001f000` = strona 31 = `FIRST-1`, bez bazy `0x00400000`). Brakuje `EUR_CR_DPM_TA_ALLOC` (`0x0648=(798U<<16)` z `desc[3]`), `EUR_CR_DPM_3D` (`0x064c=(798U<<16)` z `desc[7]`) i czyszczenia cache TPC (`0x0224`), a odczyt `PDS_PC_BASE` (`0x0B2C`) rozstrzygnie, czy błąd pochodzi z VDM/DPM czy z PDS/USE.
- Zakres: `current/payload/module/pd10-sgx-probe.c` (`pd10_sgx_ioctl_ta_submit`).
- Zmiana:
  1. Dodać zapis `0x0648U = (798U << 16)` (`EUR_CR_DPM_TA_ALLOC`) i `0x064cU = (798U << 16)` (`EUR_CR_DPM_3D`) wg `sgx-ta.h` (`desc[3]`/`desc[7]`) oraz wyzerować je przy sprzątaniu.
  2. Wyczyścić TPC przed kickiem: `writel(0x80000000U, sgx + 0x0224U)` (`EUR_CR_TE_TPCCONTROL_CLEAR`).
  3. W `TA_REGS post` dopisać `pds_pc=0x0b2c`, `dpm70c`, `dpm710`, `dpm738`.
- Weryfikacja: host `python3 current/payload/module/test-sgx-policy.py`; na PD10 w `sgx-stage6.txt` / `sgx-ta.txt` sprawdzić zmianę `BIF=0000c002/0001f000`, `pds_pc` oraz `DPM_STAT` (bez regresji Stage 6–9).
