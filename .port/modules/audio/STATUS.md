# Modul: audio
- Etap: Diagnostyka `boot-087f1c3e` (`v32.21`) — `HARDWARE_TONE` OK, testy `pd10-media` (`pcm`, `pcm-right`, `mp3-selftest`) kończą się `FAILED` bez `RC=`.
- Slowa kluczowe logow: asoc,i2s,snd,codec,audio,afe,sdm,src2,mt6329,pd10-media
- Ostatni dzialajacy punkt: `boot-087f1c3e`: `HARDWARE_TONE` (`AMP_ON=1`, `LAST_ERROR_ATTEMPT=0`, `SDM_GAIN=00007f10`).
- Ostatnia zmiana: poprawiono `volume_put()` w `pd10-audio-native.c` (`amp_set_gain_live_locked()` aktualizuje rejestry wzmocnienia PMIC `0x47`/`0x4d` w locie bez wyłączania wzmacniacza i `msleep(55)` podczas regulacji głośności).
- Oczekiwane na urzadzeniu: płynna zmiana głośności Vol+/Vol- bez chwilowego ucinania muzyki.
- Nastepny krok: (1) zweryfikować brak przerw w muzyce przy Vol+/Vol-, (2) backlog kernel bring-up: obsługa mikrofonu (ścieżka UL / ADC w MT6575 AFE + MT6329 PMIC pod wideodomofon w Home Assistant).
