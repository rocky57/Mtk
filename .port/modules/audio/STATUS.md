# Modul: audio
- Etap: Diagnostyka `boot-087f1c3e` (`v32.21`) — `HARDWARE_TONE` OK, testy `pd10-media` (`pcm`, `pcm-right`, `mp3-selftest`) kończą się `FAILED` bez `RC=`.
- Slowa kluczowe logow: asoc,i2s,snd,codec,audio,afe,sdm,src2,mt6329,pd10-media
- Ostatni dzialajacy punkt: `boot-087f1c3e`: `HARDWARE_TONE` (`AMP_ON=1`, `LAST_ERROR_ATTEMPT=0`, `SDM_GAIN=00007f10`).
- Ostatnia zmiana: w `nano-net.c` (`reap()` dla `test_tone_job`) dopisano raportowanie dokładnego `RC=%d` / `SIG=%d` do `audio-test-status.txt`.
- Oczekiwane na urzadzeniu: po uruchomieniu `TEST PCM` lub `TEST MP3` `audio-test-status.txt` na SMB wskaże dokładny kod wyjścia `pd10-media` (`RC=127` / `RC=3` / `SIG=...`).
- Nastepny krok: przebudować obraz ARM/CI, uruchomić `TEST PCM` na PD10 i odczytać `RC=` z `audio-test-status.txt` na SMB.
