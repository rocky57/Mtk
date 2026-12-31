# Plan kroku: audio (boot-69a393ff)

- **Hipoteza**: `CAP_CUR_DIAG` pokazało `vul_cur=00000180` (`dac0=00001009`, `ul_src0=00020403`). Na MT6575 `AFE_VUL_CUR` (`0x0084`) zwraca względny offset `0..0x180` (rozmiar `AFE_VUL_SYSRAM` = 384 B), nie adres bazowy `0x2700` ani `0xc203a700`. Dlatego `cap_poll_fn()` nie rozpoznawało `vul_cur=0x180` i nie kopiowało próbek z `a->sram + 0x2700`.
- **Zakres**: `current/payload/module/pd10-audio-native.c` (`cap_poll_fn`).
- **Zmiana**: W `cap_poll_fn()` akceptować `cur <= vul_len` (`0x180U`) jako względny offset pierścienia `AFE_VUL_SYSRAM` (`sram_pos = (cur == vul_len) ? 0 : (cur & ~3U)`) i kopiować próbki z `a->sram + 0x2700U` do `a->cap_dma_area`.
- **Weryfikacja**: `python3 current/payload/native/test-audio-driver.py`; na PD10 test mikrofonu (`audio-test-mic.txt`: `MIC_TEST PASS frames=32000 peak=...`, `TEST=mic STATE=PASS`).
