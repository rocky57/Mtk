# Modul: audio
- Etap: Ujednolicenie locka PCM (`/run/pd10/pcm-owner.lock`) oraz toru audio w `pd10-video.c` (dual-mono + live `local-volume.txt`); tor `pd10-audio-native` działa na `boot-d23af623`/`boot-0880d80a`.
- Slowa kluczowe logow: asoc,i2s,snd,codec,audio,afe,sdm,src2,mt6329,pd10-media
- Ostatni dzialajacy punkt: `boot-0880d80a`: `pd10-audio-native` live, radio `44100->48000` OK, brak `AUDIO_FAIL`.
- Ostatnia zmiana: `media-hub.h` i `pd10-video.c` używają wspólnego `/run/pd10/pcm-owner.lock`; `pd10-video.c` miksuje stereo->dual-mono `(L+R)/2` i skaluje głośność z `/run/pd10/local-volume.txt`.
- Oczekiwane na urzadzeniu: brak wyścigu `-EBUSY` między wideo (YouTube/HA) a `pd10-media`/radiem/budzikiem, pełny dźwięk mono na jednym głośniku PD10 i płynna regulacja Vol+/Vol- (`eed0627c`).
- Nastepny krok: (1) uruchomić `audio-test-matrix` (D0/D3/D4/D5) na PD10 pod kątem przełączenia domyślnego `D0` na sprzętowe AFE IRQ1 (SPI 91), (2) backlog kernel bring-up: obsługa mikrofonu (ścieżka UL / ADC w MT6575 AFE + MT6329 PMIC).
