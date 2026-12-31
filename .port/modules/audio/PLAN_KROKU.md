# Plan kroku: audio (boot-fa10a088)

- **Hipoteza**: Test mikrofonu (`pcmC0D0c`) padł na `BANK=ABB REG=354 EXPECTED=0100 OBSERVED=0000`, bo w `pd10-audio-source-profile.h` użyto błędnych offsetów `0x350..0x380` dla `AUDIO_CON20..32` — w MT6575 (`auddrv_register.h`) między `AUDIO_CON17` (`0x344`) a `AUDIO_CON20` (`0x380`) jest luka, więc `AUDIO_CON20..32` leżą pod `0x380..0x3b0`. Dodatkowo w `pd10-audio-native.c` `VUL_BASE/CUR/END` były ustawione na `0x050/0x054/0x058` (to `AFE_DL2`), zamiast `0x080/0x084/0x088` (`AFE_VUL`).
- **Zakres**: `current/payload/module/pd10-audio-source-profile.h` (`pd10_source_capture_analog`), `current/payload/module/pd10-audio-native.c` (`VUL_BASE/CUR/END`).
- **Zmiana**:
  1. W `pd10-audio-source-profile.h` poprawić offsety `AUDIO_CON20/21/22/23/29/30/32` z `0x350/354/358/35c/374/378/380` na `0x380/384/388/38c/3a4/3a8/3b0`.
  2. W `pd10-audio-native.c` poprawić `VUL_BASE/CUR/END` z `0x050/0x054/0x058` (`AFE_DL2`) na `0x080/0x084/0x088` (`AFE_VUL`).
- **Weryfikacja**: `python3 current/payload/native/test-audio-driver.py`, a na PD10 test mikrofonu (`audio-test-mic.txt`: `MIC_TEST PASS`, `TEST=mic STATE=PASS`).
