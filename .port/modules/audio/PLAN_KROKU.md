# Plan kroku: audio (boot-f67eaa44)

- **Hipoteza**: Cały `cap_prepare()` (wszystkie rejestry `ABB 0x440..0x3b0` i `AFE`) przeszedł w 100% bez błędu (`DAC0=00001009`, `DAC1=00010000`), ale `READI` dostało timeout `errno=5 (EIO)`, bo w MT6575 `AFE_VUL` zapisuje do wewnętrznego `AFE_SYSRAM` (`0x2700..0x2880`, 384 B ring), nie do DRAM — więc `VUL_CUR` (`0x0084`) leży poza zakresem `a->cap_dma` i `cap_poll_fn()` odrzuca go jako nieprawidłowy kursor.
- **Zakres**: `current/payload/module/pd10-audio-native.c` (`cap_poll_fn`, `cap_trigger`).
- **Zmiana**:
  1. W `cap_poll_fn()` dodać obsługę kursora `VUL_CUR` w wewnętrznym `AFE_SYSRAM` (`AUDIO_SRAM_PA + 0x2700 .. + 0x2880`, 384 B ring) z kopiowaniem próbek z `a->sram + 0x2700` do `a->cap_dma_area` oraz jednorazowym logiem `VUL_CUR` przy starcie/pierwszym pollu (`CAP_CUR_DIAG`).
- **Weryfikacja**: `python3 current/payload/native/test-audio-driver.py`; na PD10 test mikrofonu (`audio-test-mic.txt`: `MIC_TEST PASS frames=32000 peak=...` lub dokładna wartość `CAP_CUR_DIAG` w `kernel-boot.log`).
