# Status modułu: audio (MT6575 AFE + ABB, Linux 5.19)

- **Ostatni test sprzętowy (`boot-1a624356`, `b457-289f9e2`)**:
  - AWB DMA działa w 100% (`MIC_TEST PASS frames=32000`, `awb_cur` = 64000 B/s, `top=80000000`), ale `peak=0 nonzero=0` (wyłączony analogowy tor mikrofonu).
- **Zmieniono**:
  - `current/payload/module/pd10-audio-source-profile.h`: pełna sekwencja MT6575 `LADIN_Microphone1` w `pd10_source_capture_analog` (`AUDIO_CON23=0xCC00`, `CON21/22=0x1100`, `CON20=0x3f3f`, `CON34=0x8000` VMIC, `CON31=0x8000`, `CON14=0x00c0`, `CON24=0`, `NCP0/1`, `ABB+0x100`) i gaszenie w `poweroff`.
- **Oczekiwane na urządzeniu**: `MIC_TEST PASS frames=32000 peak>0 nonzero>0` w `audio-test-mic.txt`.
- **Następny krok**: commit → build CI → Full eMMC OTA → test mikrofonu na PD10.
