# Status modułu: audio (MT6575 AFE + ABB, Linux 5.19)

- **Ostatni test sprzętowy (`boot-3c013102`, `b438-4224730`)**:
  - `audio-test-mic.txt`: `Mic PCM setup failed: stage=PREPARE errno=5` — `AUDIO_FAIL OP=profile-readback BANK=ABB REG=354 EXPECTED=00000100 OBSERVED=00000000`.
- **Przyczyna**: `cap_prepare()` nie czekało `usleep_range(1000, 2000)` po `SC_CLKREQ2MD` (w przeciwieństwie do `begin_path()`), a `pd10_source_capture_analog` nie włączało bloków zasilania `ABB` (`AUDIO_LDO0/1/2`, `AUDIO_GLB0/1`, `AUDIO_REG1`) przed zapisem `AUDIO_CON20..32`.
- **Zmieniono**:
  - `current/payload/module/pd10-audio-native.c`: w `cap_prepare()` dodano `usleep_range(1000, 2000)` oraz weryfikację readback `SC_CLKREQ2MD` i `AFE TOP`.
  - `current/payload/module/pd10-audio-source-profile.h`: w `pd10_source_capture_analog` dodano włączenie `AUDIO_LDO0/1/2`, `AUDIO_GLB0/1`, `AUDIO_REG1` przed `AUDIO_CON3`/`AUDIO_CON20..32`.
- **Oczekiwane na urządzeniu**: `pcmC0D0c` przechodzi `PREPARE` bez błędu `ABB 0x354`, a `audio-test-mic.txt` raportuje `MIC_TEST PASS frames=32000 peak=...` (`TEST=mic STATE=PASS`).
- **Następny krok**: commit → build CI → Full eMMC OTA (zmieniony moduł `pd10-audio-native.ko`) → weryfikacja testu mikrofonu na PD10.
