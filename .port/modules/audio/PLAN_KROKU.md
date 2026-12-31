# Plan kroku: audio (boot-dfc449fa)

- **Hipoteza**: Wszystkie 12 poprzednich rejestrów `ABB` (w tym `AUDIO_CON20..30` pod `0x380..0x3a8`) przeszły readback w 100%! Jedynie ostatni krok `AUDIO_CON32` (`0x3b0`) zwrócił `OBSERVED=0x1515` dla `EXPECTED=0x1f1f`, ponieważ w MT6575 bity `1, 3, 9, 11` w `AUDIO_CON32` są niezaimplementowane/read-as-0 (zapisywalna maska to `0x1515`).
- **Zakres**: `current/payload/module/pd10-audio-source-profile.h` (`pd10_source_capture_analog`).
- **Zmiana**: zmienić wpis `0x3b0` (`AUDIO_CON32`) z `mask=0xffff, value=0x1f1f` na `mask=0x1515, value=0x1515`.
- **Weryfikacja**: `python3 current/payload/native/test-audio-driver.py`, a na PD10 test mikrofonu (`audio-test-mic.txt`: `MIC_TEST PASS frames=32000 peak=...`, `TEST=mic STATE=PASS`).
