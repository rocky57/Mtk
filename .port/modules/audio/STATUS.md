# Status modułu: audio (MT6575 AFE + ABB, Linux 5.19)

- **Ostatni test sprzętowy (`boot-fa10a088`, `b439-aa90913`)**:
  - `audio-test-mic.txt`: `0x440..0x4c4` przeszły readback, ale `ABB REG=0x354 EXPECTED=0100 OBSERVED=0000`.
- **Przyczyna**: w MT6575 (`auddrv_register.h`) `AUDIO_CON20..32` leżą pod `0x380..0x3b0` (nie `0x350..0x380`), a `AFE_VUL_BASE/CUR/END` pod `0x080/0x084/0x088` (nie `0x050/0x054/0x058`, które są `AFE_DL2`).
- **Zmieniono**:
  - `current/payload/module/pd10-audio-source-profile.h`: poprawiono offsety `AUDIO_CON20/21/22/23/29/30/32` na `0x380/384/388/38c/3a4/3a8/3b0`.
  - `current/payload/module/pd10-audio-native.c`: poprawiono `VUL_BASE/CUR/END` na `0x080/0x084/0x088`.
- **Oczekiwane na urządzeniu**: `pcmC0D0c` przechodzi `PREPARE` bez błędu `ABB`, a `audio-test-mic.txt` raportuje `MIC_TEST PASS frames=32000 peak=...` (`TEST=mic STATE=PASS`).
- **Następny krok**: commit → build CI → Full eMMC OTA → weryfikacja testu mikrofonu w Ustawienia → Audio.
