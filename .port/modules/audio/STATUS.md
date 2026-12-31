# Status modułu: audio (MT6575 AFE + ABB, Linux 5.19)

- **Ostatni test sprzętowy (`boot-c8ebfd03`, `b447-0c5ee45`)**:
  - `CAP_CUR_DIAG`: `vul_cur=00000180` (`dac0=00001009`, `ul_src0=00020403`), `READI` timeout `errno=5`.
- **Zmieniono**:
  - `current/payload/module/pd10-audio-native.c`: w `cap_poll_fn()` logowanie `CAP_CUR_DIAG` dla `n=1` oraz `n=5` (~200 ms), żeby potwierdzić, czy `VUL_CUR` stoi w miejscu.
- **Oczekiwane na urządzeniu**: wpis `CAP_CUR_DIAG n=5 vul_cur=...` w `kernel-boot.log`.
- **Następny krok**: commit → build CI → Full eMMC OTA → odczyt `CAP_CUR_DIAG n=5`.
