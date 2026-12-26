# Plan 1 kroku (audio)
- Hipoteza: W `boot-087f1c3e` (`v32.21`) `HARDWARE_TONE` działa (`LAST_ERROR_ATTEMPT=0`), ale wszystkie testy `pd10-media` (`pcm`, `pcm-right`, `mp3-selftest`) kończą się `SERVICE_STATE=FAILED` bez logów `audio-test*.txt` na SMB, co oznacza cichy błąd uruchomienia lub `EBUSY`/`ENODEV`/`PCM_IO` w `pd10-media`.
- Zakres:
  - `current/payload/nanonet/nano-net.c` (`reap()` dla `test_tone_job`, zapis `WEXITSTATUS`/`WTERMSIG` do `audio-test-status.txt`)
  - `current/payload/media/pd10-media.c` (spójny komunikat błędu `pcm_setup_failed` / `play_segment`)
- Zmiana:
  1. W `reap()` (`nano-net.c`) przy zakończeniu `test_tone_job` z błędem zapisać do `audio-test-status.txt` dokładny kod wyjścia (`RC=%d` lub `SIG=%d`) zamiast ogólnego `"see matching PCM test log"`.
  2. Zweryfikować, dlaczego `audio-test.txt` nie powstał lub nie został wysłany na SMB przy `SERVICE_STATE=FAILED`.
- Weryfikacja:
  1. Host (GCC/Clang): `test-pcm-owner.py`, `test-pcm-io.py`, `test-audio-control.py`.
  2. PD10: uruchomić `TEST PCM` i sprawdzić dokładny `RC=` w `audio-test-status.txt` na SMB.
