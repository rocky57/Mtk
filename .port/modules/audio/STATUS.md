# Status modułu: audio (MT6575 AFE + ABB, Linux 5.19)

- **Ostatni test sprzętowy (`boot-2b3d7a12`, `b448-0b59f3c`)**:
  - `CAP_CUR_DIAG n=1,5`: `vul_cur=00000180` (stoi), `ul_src0=00020403`, `AFE_TOP=80000078`, `READI errno=5`.
- **Zmieniono**:
  - `current/payload/module/pd10-audio-source-profile.h`: `AFE_UL_SRC_0` (`0x114`) ustawione na `0x000a0001` (maska `0x001e0783`, zgodnie z MT6575 `AudioAfe.cpp`).
  - `current/payload/module/pd10-audio-native.c`: `cap_prepare()` czyści `0x00010074` w `AUDIO_TOP_CON0`, usuwa zapisy do nieistniejących `0x080`/`0x088`, a `CAP_CUR_DIAG` loguje `top=`.
- **Oczekiwane na urządzeniu**: `vul_cur` rusza z `0x180`, `top` ma wyzerowane bity PDN, `audio-test-mic.txt` przechodzi bez `errno=5`.
- **Następny krok**: commit → build CI → Full eMMC OTA → weryfikacja testu mikrofonu na PD10.
