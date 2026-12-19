# Modul: audio
- Etap: Krok 1 — wyrównanie cyfrowego wzmocnienia AFE PCM do stockowego Androida PD10 (przed odsłuchem na PD10)
- Slowa kluczowe logow: asoc,i2s,snd,codec,audio,afe,sdm,src2,mt6329
- Ostatni dzialajacy punkt: natywny tor ALSA DL1 + wzmacniacz MT6329 (`speaker_gain=4`) gra na PD10, ale zbyt cicho przez zaniżony gain AFE (`0x10` / `0xf000ffff`) i programowe `v/=4` w `pd10-media.c`.
- Ostatnia zmiana: w `pd10-audio-source-profile.h` podniesiono w torze PCM `AFE_SDM_GAIN_STAGE` (`0x168`) z `0x10` na `0x1e` (0 dB) oraz `AFE_DL_SRC2_2` (`0x10c`) z `0xf000ffff` na `0xffffffff` (zgodnie z `mp3-low`/`mp3-high` stock Androida), bez zmian w teście wzmacniacza i `MT6329`; zaktualizowano `test-audio-source-profile.py` i `pd10-audio-host-test.c`.
- Oczekiwane na urzadzeniu: ~2x głośniejsze (+6 dB) odtwarzanie wszystkich źródeł PCM (budzik tonowy, budzik MP3, testy PCM, MP3) bez przesterowania ani regresji rollbacku.
- Nastepny krok: przetestować głośność na PD10; jeśli MP3 nadal będzie za ciche przez `-DPD10_NATIVE_AUDIO_TEST_VOLUME=1` (`v/=4`), zaplanować Krok 2 w `pd10-media.c` / `build-media.sh`.
