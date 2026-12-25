# Modul: audio
- Etap: Krok 2 — 8-stopniowa regulacja głośności `0..8` (co 12,5%) i zdjęcie programowego tłumika `v/=4` (−12 dB) w MP3
- Slowa kluczowe logow: asoc,i2s,snd,codec,audio,afe,sdm,src2,mt6329
- Ostatni dzialajacy punkt: natywny tor ALSA DL1 + MT6329 (`SDM=0x1e`, `SRC2_2=0xffffffff`) grał czysto na PD10, ale `4/4` odpowiadało połowie oczekiwanej głośności przez `-DPD10_NATIVE_AUDIO_TEST_VOLUME=1` (`v/=4` = −12 dB) i sztywne 4 kroki `0..4` (co 25%).
- Ostatnia zmiana:
  1. W `pd10-audio-native.c` rozszerzono `"Speaker Playback Volume"` do `0..8` (krok 3 dB / 12,5%: `0/8` mute `SRC2_2=0`, `1/8..5/8` `SDM=0x10` + `SPK_VOL 0..4` gdzie `4/8` = −9 dB ≈ połowa skali, `6/8..7/8` `SDM=0x1e` + `SPK_VOL 3..4` = pełny stock PD10, `8/8` `SPK_VOL=5` +3 dB zapasu, domyślnie `7/8`), z live update przy `profile_on` i pełnym rollbackiem `undo`.
  2. Zaktualizowano `pd10-audio-control.c`, `hardware-key-policy.h` i `hardware-keys.h` do skali `0..8` (`Glosnosc: %d/8`, trwały zapis `/etc/pd10-speaker-gain`).
  3. W `build-media.sh` wyłączono domyślny dzielnik `v/=4` (`PD10_AUDIO_TEST_VOLUME:-0`), odblokowując pełne +12 dB dla MP3 przy zachowaniu soft-limitera budzika offline (`1..70%`); rozszerzono testy `test-audio-driver.py`, `test-audio-control.py`, `test-hardware-keys.py`, `test-pcm-io.py`.
- Oczekiwane na urzadzeniu: płynna 8-stopniowa regulacja `0/8..8/8` klawiszami `VOL+/VOL-` (co 12,5%), `0/8` cisza, `3/8–4/8` ≈ dawne `4/4`, `7/8–8/8` ~2× głośniejszy dźwięk (+12..+15 dB) bez przesteru i z zachowaniem STOP/rollbacku.
- Nastepny krok: przebudować obraz ARM i wykonać odsłuch `0/8..8/8`, `TEST MP3` oraz budzika offline na fizycznym PD10.
