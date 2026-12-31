# Plan kroku: audio (boot-3c013102)

- **Hipoteza**: Test mikrofonu (`pcmC0D0c`) pada w `PREPARE` na pierwszym niezerowym rejestrze `ABB` (`REG=0x354 EXPECTED=0x0100 OBSERVED=0x0000`), bo `cap_prepare()` w `pd10-audio-native.c:1431-1435`:
  1. nie czeka `usleep_range(1000, 2000)` po zapisie `SC_CLKREQ2MD` (w przeciwieństwie do `begin_path():891`), więc zegar magistrali `ABB` nie zdąży się ustabilizować,
  2. nie włącza bloków zasilania/zegara `ABB` (`AUDIO_LDO0/1/2`, `AUDIO_GLB0`, `AUDIO_REG1` z `pd10_source_analog`) przed zapisami `AUDIO_CON20..32`, przez co cały bank `ABB` zwraca `0x0000`.
- **Zakres**: `current/payload/module/pd10-audio-native.c` (`cap_prepare`), `current/payload/module/pd10-audio-source-profile.h` (`pd10_source_capture_analog`).
- **Zmiana**:
  1. W `cap_prepare()` dodać `usleep_range(1000, 2000)` i weryfikację readback `SC_CLKREQ2MD` oraz `AFE TOP` (analogicznie do `begin_path()`).
  2. W `pd10_source_capture_analog` przed `AUDIO_CON20..32` włączyć zasilanie analogowe `ABB` (`AUDIO_LDO0/1/2` `0x440/0x444/0x448`, `AUDIO_GLB0/1` `0x480/0x484`, `AUDIO_REG1` `0x4c4`, `AUDIO_CON3` `0x30c`).
- **Weryfikacja**: `python3 current/payload/native/test-audio-driver.py`, a na PD10 `audio-test-mic.txt` (`MIC_TEST PASS frames=32000 peak=...`, `TEST=mic STATE=PASS`).
