# Status modułu: audio (MT6575 AFE + ABB, Linux 5.19)

- **Ostatni test sprzętowy (`boot-69a393ff`, `b443-499f015`)**:
  - `CAP_CUR_DIAG`: `vul_cur=00000180` (`dac0=00001009`, `ul_src0=00020403`) — `AFE_VUL_CUR` zwraca względny offset `0..0x180` w `AFE_VUL_SYSRAM` (384 B).
- **Zmieniono**:
  - `current/payload/module/pd10-audio-native.c`: w `cap_poll_fn()` dodano obsługę `cur <= 0x180U` jako względnego offsetu pierścienia `AFE_VUL_SYSRAM` z kopiowaniem do `a->cap_dma_area`.
- **Oczekiwane na urządzeniu**: `audio-test-mic.txt` raportuje `MIC_TEST PASS frames=32000 peak=...` (`TEST=mic STATE=PASS`).
- **Następny krok**: commit → build CI → Full eMMC OTA → weryfikacja testu mikrofonu w Ustawienia → Audio.
