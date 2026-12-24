# Plan kroku — sgx_ta (po boot-63e84d9f / b209-dddbab2 + audyt libGLESv2_mtk.so i sgx531defs.h)
- Hipoteza: audyt `libGLESv2_mtk.so` potwierdził 100% zgodność `sgx-ta.h` (`ta_task`, `ta_solid_state`, `TA_STATE_PDS`, `INDEX_LIST`). W `boot-63e84d9f` wszystkie trzy warianty (`screen`, `NDC`, `NDC_012 + s[0]=0x90c1`) dały `bbox=000001ff/000001ff` i `POOL_NONZERO=0`, ponieważ w `pd10-sgx-probe.c:1780-1792` **nigdy nie zapisaliśmy `EUR_CR_MTE_SCREEN` (`0x0248`)**, **`EUR_CR_MTE_WCLAMP` (`0x0244`)** ani **`EUR_CR_MTE_WCOMPARE` (`0x0240`)** — po resecie MTE miało więc ekran `0×0` pikseli i `WCLAMP=0.0f` przy `WCLAMPEN=1` (`0x023c=0xa2`).
- Zakres/plik/funkcja: `current/payload/module/pd10-sgx-probe.c` (`pd10_sgx_ioctl_ta_submit`, linie ~1790–1792 i ~1850).
- Zmiana:
  1. Dodać zapis przed kickiem TA:
     - `writel(0x00000000U, sgx + 0x0240U);` (`EUR_CR_MTE_WCOMPARE = 0.0f`)
     - `writel(0x3727c5acU, sgx + 0x0244U);` (`EUR_CR_MTE_WCLAMP = 1e-5f`)
     - `writel((63U << 12) | 63U, sgx + 0x0248U);` (`EUR_CR_MTE_SCREEN = 63x63` dla celu `64x64`)
  2. Dopisać `mte_scr=%08x` (`0x0248`) do `TA_REGS post:` dla potwierdzenia readbacku.
- Weryfikacja (host): `python3 current/payload/module/test-sgx-policy.py` i `git diff --check`.
- Weryfikacja (PD10): sprawdzić w `sgx-ta.txt`, czy `POOL_NONZERO > 0` i zmieniło się `TA_OUT DESC=`, oraz `bbox=` / `mte_scr=0003f03f` w `kernel-boot.log`.
