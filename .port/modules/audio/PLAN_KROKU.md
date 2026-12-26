# Plan 1 kroku (audio)
- Hipoteza: Brak odtwarzania MP3/radia i niestabilność wynikają z braku logowania błędów z `pd10-media mp3-stream` (błędy PCM `EBUSY=75`/`ENODEV=4`/dekoder giną), przedwczesnego statusu `"Radio gra"`, kolizji blokady `/run/pd10/pcm-owner.lock` między MP3 a radiem oraz braku obsługi chunked/nie-MP3 w `radio_stream_worker()`; dodatkowo brak aktualnego logu sprzętowego (`/Volumes/Dane/PD10/Logs` i `Downloads/PD10-USB-*.log` niedostępne).
- Zakres:
  - `current/payload/nanonet/nano-net.c` (`radio_stream_worker`, `radio_local_stop`, `reap`)
  - `current/payload/nanonet/music-native.h` (`music_native_execute`, `radio_play_local`, wzajemne wykluczanie MP3/radio)
  - `current/payload/media/pd10-media.c` (`play_stream` diagnoza `rc`/`errno`/`stderr`)
  - `current/payload/home/music-ui.h` (jeden wspólny przełącznik wyjścia `GŁOŚNIK / CAST` w nagłówku zamiast 5 przycisków Cast + odczyt `radio-local-status.txt`)
- Zmiana (diagnostyka + stabilizacja):
  1. W `radio_stream_worker()` przekierować `stderr` potomka `pd10-media` do `/run/pd10/radio-local.log` i zapisywać rzeczywisty kod `HTTP`, `Content-Type`, liczbę przekierowań oraz `exit code` `pd10-media` (`WEXITSTATUS`) do `/run/pd10/radio-local-status.txt`.
  2. Przed startem `radio_play_local` zatrzymać poprzednie lokalne MP3 (i odwrotnie), żeby uniknąć `75 (EBUSY)` na `/run/pd10/pcm-owner.lock`.
  3. Ustawiać status `"Radio gra"` dopiero po odebraniu pierwszych bajtów z dekodera/otwarciu strumienia (nie przed `execl`).
  4. Skonsolidować UI do **3 zakładek (`MP3 | RADIO | SPOTIFY`)** i **jednego wspólnego przycisku wyjścia (`GŁOŚNIK` / `CAST: <nazwa>`)** w nagłówku.
- Weryfikacja:
  1. Host (GCC/Clang): `test-radio-m3u.py`, `test-music-bento.py`, `test-pcm-owner.py`, `test-pcm-io.py`, `test-net.py` (CI Linux).
  2. PD10: zamontować `/Volumes/Dane/PD10/Logs` lub pobrać `radio-local-status.txt`, `radio-local.log` i `audio-test-result.txt`, żeby potwierdzić kod wyjścia `pd10-media` i `HTTP`/`Content-Type` stacji.
