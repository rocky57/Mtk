# Plan kroku: audio (boot-c8ebfd03)

- **Hipoteza**: `CAP_CUR_DIAG` pokazuje `vul_cur=00000180` (stoi w miejscu, więc `delta == 0` i `READI` dostaje timeout `EIO`), mimo że `dac0=00001009` (`VUL_ON` + `AFE_ON`) i `ul_src0=00020403` są włączone. W `pd10-audio-native.c` (`cap_prepare` / `pd10_source_capture_ul`) nie ustawiliśmy `AFE_CONN` (ścieżki `UL_SRC` → `VUL` w `AFE_CONN1`/`AFE_CONN2` lub `AFE_I2S_CON1`) ani `AFE_VUL_BASE`/`END` (`0x080/0x088` wskazują na `0x2700..0x2880`? nie, `0x080` to `AFE_VUL_BASE` w MT6575!).
- **Zakres**: `current/payload/module/pd10-audio-native.c` (`cap_poll_fn` — logowanie `vul_cur` po 200 ms, żeby zobaczyć czy kursor w ogóle drga).
- **Zmiana**: W `cap_poll_fn()` po 5. pollu (~200 ms) zalogować raz `CAP_POLL5 vul_cur=%08x` oraz `afe_top=%08x dac0=%08x dac1=%08x`.
- **Weryfikacja**: `python3 current/payload/native/test-audio-driver.py`; na PD10 `CAP_POLL5` w `kernel-boot.log` potwierdzi, czy `VUL_CUR` stoi na `0x180`.
