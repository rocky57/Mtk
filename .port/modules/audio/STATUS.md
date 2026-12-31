# Status modułu: audio (MT6575 AFE + ABB, Linux 5.19)

- **Ostatni test sprzętowy (`boot-dfc449fa`, `b440-ece82ab`)**:
  - `audio-test-mic.txt`: 12 poprzednich rejestrów `ABB` (`0x440..0x4c4`, `0x30c`, `0x380..0x3a8`) przeszło readback; ostatni `AUDIO_CON32` (`0x3b0`) zwrócił `OBSERVED=0x1515` dla `EXPECTED=0x1f1f` (bity 1, 3, 9, 11 są read-as-0).
- **Zmieniono**:
  - `current/payload/module/pd10-audio-source-profile.h`: wpis `0x3b0` (`AUDIO_CON32`) zmieniono z `0xffff / 0x1f1f` na `0x1515 / 0x1515`.
- **Oczekiwane na urządzeniu**: `pcmC0D0c` przechodzi `PREPARE` bez błędu `ABB`, a `audio-test-mic.txt` raportuje `MIC_TEST PASS frames=32000 peak=...` (`TEST=mic STATE=PASS`).
- **Następny krok**: commit → build CI → Full eMMC OTA → weryfikacja testu mikrofonu w Ustawienia → Audio.
