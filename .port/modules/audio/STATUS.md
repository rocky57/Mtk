# Status modułu: audio (MT6575 AFE + ABB, Linux 5.19)

- **Ostatni test sprzętowy (`boot-f67eaa44`, `b441-a12915a`)**:
  - Cały `cap_prepare()` przeszedł w 100% (`ERRNO=0`, `DAC0=00001009`, `DAC1=00010000`), ale `READI` dostało timeout `errno=5`, bo w MT6575 `AFE_VUL` zapisuje do wewnętrznego `AFE_SYSRAM` (`0x2700..0x2880`), nie do DRAM.
- **Zmieniono**:
  - `current/payload/module/pd10-audio-native.c`: w `cap_poll_fn()` dodano obsługę kursora `VUL_CUR` w wewnętrznym `AFE_SYSRAM` (`0x2700..0x2880`, ring 384 B) z kopiowaniem próbek do `a->cap_dma_area` oraz jednorazowy log `CAP_CUR_DIAG`.
- **Oczekiwane na urządzeniu**: `audio-test-mic.txt` raportuje `MIC_TEST PASS frames=32000 peak=...` (`TEST=mic STATE=PASS`) lub dokładny adres `CAP_CUR_DIAG` w `kernel-boot.log`.
- **Następny krok**: commit → build CI → Full eMMC OTA → weryfikacja testu mikrofonu w Ustawienia → Audio.
