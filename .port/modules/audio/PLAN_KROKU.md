# Plan kroku: audio (boot-1a624356)

- **Hipoteza**: AWB DMA już działa w 100% (`MIC_TEST PASS frames=32000`, `awb_cur` przesuwa się dokładnie 64000 B/s = 16 kHz stereo, `top=80000000`), ale próbki są zerowe (`peak=0 nonzero=0`), bo w `pd10_source_capture_analog` analogowy tor mikrofonu jest wyłączony: `AUDIO_CON23` (`0x38c`) ma `0x4400` („close MIC power” wg MT6575 `AudioYusuApStreamIn.cpp`) zamiast `0xCC00`, `AUDIO_CON21`/`22` mają `0x0100`/`0x0200` zamiast `0x1100`, `AUDIO_CON20` ma gain `0x0000`, a brakuje `AUDIO_CON31=0x8000`, `AUDIO_CON34=0x8000` (VMIC), `AUDIO_CON14=0x00c0`, `AUDIO_CON24=0x0000`, `AUDIO_NCP0=0x102b` oraz `ABB+0x100=0x8020`.
- **Zakres**: `current/payload/module/pd10-audio-source-profile.h` (`pd10_source_capture_analog`, `pd10_source_capture_poweroff`).
- **Zmiana**:
  1. W `pd10_source_capture_analog` ustawić pełną sekwencję MT6575 `LADIN_Microphone1` z `AudioYusuApStreamIn.cpp`: `ABB+0x100` (`0x8020`), `AUDIO_NCP0` (`0x400`=`0x102b`), `AUDIO_NCP1` (`0x404`=`0x0600`), `AUDIO_CON31` (`0x3ac`=`0x8000`), `AUDIO_CON20` (`0x380`=`0x3f3f`), `AUDIO_CON34` (`0x3b8`=`0x8000`), `AUDIO_CON14` (`0x338`=`0x00c0`, maska `0xc0c0`), `AUDIO_CON24` (`0x390`=`0x0000`), `AUDIO_CON23` (`0x38c`=`0xCC00`), `AUDIO_CON21` (`0x384`=`0x1100`), `AUDIO_CON22` (`0x388`=`0x1100`).
  2. W `pd10_source_capture_poweroff` dodać gaszenie `AUDIO_CON23=0x4400`, `AUDIO_CON34=0x0000`, `AUDIO_CON31=0x0000`, `AUDIO_CON20=0x0000`.
- **Weryfikacja**: `test-audio-driver.py` (CI Linux); na PD10 `MIC_TEST PASS frames=32000 peak>0 nonzero>0` w `audio-test-mic.txt`.
