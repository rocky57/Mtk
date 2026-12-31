# Plan 1 kroku (audio)
- Hipoteza: Tor playback `pd10-audio-native` działa czysto (`boot-0880d80a`/`boot-d23af623`, brak `AUDIO_FAIL`, radio `44100->48000` OK, stary plan z 26.12 wdrożony w `c38e731a`), ale audyt integracji ujawnia dwa aktywne długi: (1) `pd10-video.c` + `media-hub.h` używają osobnego locka `/run/pd10/pcm.lock` zamiast `/run/pd10/pcm-owner.lock` (wyścig `-EBUSY` z `pd10-media`/budzikiem), nie miksują stereo->dual-mono pod 1 głośnik PD10 i ignorują `/run/pd10/local-volume.txt`; (2) domyślne `pcmC0D0p` wciąż używa 5 ms pollingu hrtimer, bo `D4`/`D5` (AFE IRQ1 SPI 91) nie przeszły jeszcze `audio-test-matrix` na sprzęcie.
- Zakres:
  - `current/payload/nanonet/media-hub.h` (`media_hub_start`: ścieżka locka PCM)
  - `current/payload/media/pd10-video.c` (`main` domyślny `pcm_lock`, `alsa_write_frames`: dual-mono + live `/run/pd10/local-volume.txt`)
  - `current/payload/media/test-vcodec-media.py` / `current/payload/media/test-pcm-owner.py` (regresja wspólnego locka)
- Zmiana:
  1. Ujednolicić ścieżkę locka PCM na `/run/pd10/pcm-owner.lock` w `media-hub.h:190` i `pd10-video.c:681` (wspólna wyłączność z `pd10-media`, radiem i budzikiem).
  2. W `pd10-video.c` dodać bezpieczny miks stereo->dual-mono `(L+R)/2` (jak `mp3_stereo_to_mono`) oraz okresowy odczyt `/run/pd10/local-volume.txt` w ścieżce `alsa_write_frames()`.
  3. Zaktualizować `.port/modules/audio/STATUS.md` (zamknąć przestarzały etap `boot-087f1c3e`, odnotować status IRQ1 i backlog mikrofonu UL/ADC).
- Weryfikacja:
  1. Host: `python3 current/payload/media/test-vcodec-media.py`, `test-pcm-owner.py`, `test-pcm-io.py`, `current/payload/native/test-audio-driver.py`, `python3 tools/pd10-quality.py`.
  2. PD10: (a) test YouTube/HA vs radio/budzik (brak wyścigu `EBUSY`, regulacja głośności z UI i Vol+/Vol- bez cięcia), (b) jednorazowo uruchomić `audio-test-matrix` (D0/D3/D4/D5) i sprawdzić `audio-matrix-results.txt` na SMB jako bramkę do przełączenia domyślnego `D0` z 5 ms pollingu na sprzętowe IRQ1.
