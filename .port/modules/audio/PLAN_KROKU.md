# Plan kroku: audio (boot-27e81c13)

- **Hipoteza**: `CAP_CUR_DIAG n=1` i `n=5` potwierdziły, że `vul_cur=00000180` stoi w miejscu, mimo `dac0=00001009` i `ul_src0=00020403` — ścieżka `UL_SRC` → `VUL` nie jest podłączona w `AFE_CONN` lub `AFE_UL_SRC_0` / `AFE_VUL_BASE` (`0x080`).
- **Zakres**: `current/payload/module/pd10-audio-source-profile.h` (`pd10_source_capture_ul`).
- **Zmiana**: Sprawdzić w `auddrv_kernel_driver.c` (MT6575) rejestry włączane przy `VUL` capture (`AFE_CONN1`/`AFE_CONN2` lub `AFE_UL_SRC_0`/`AFE_I2S_CON1`) i dodać brakujący zapis do `pd10_source_capture_ul`.
- **Weryfikacja**: `python3 current/payload/native/test-audio-driver.py`; na PD10 test mikrofonu (`audio-test-mic.txt`).
