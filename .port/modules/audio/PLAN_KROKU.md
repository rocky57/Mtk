# Plan 1 kroku (audio)
- Hipoteza: Po wyrównaniu cyfrowego AFE do 0 dB (`SDM=0x1e`, `SRC2_2=0xffffffff`) odtwarzanie MP3 na poziomie `4/4` nadal jest tłumione o −12 dB (25% amplitudy, czyli ~połowa odczuwalnej głośności), ponieważ `build-media.sh:21` kompiluje `pd10-media` z `-DPD10_NATIVE_AUDIO_TEST_VOLUME=1` (`v/=4` w `pd10-media.c:183`), a kontrolka ALSA `"Speaker Playback Volume"` oraz klawisze `VOL+/VOL-` mają sztywny zakres `0..4` (skok co 25%).
- Zakres:
  - `current/payload/module/pd10-audio-native.c` (`MAX_SPEAKER_GAIN`, `volume_info/get/put`, `pcm_prepare`, tabela 9 stanów `0..8`)
  - `current/payload/native/pd10-audio-control.c` (obsługa i walidacja `volume 0..8`)
  - `current/payload/home/hardware-key-policy.h` i `current/payload/home/hardware-keys.h` (`hw_gain_step` `0..8`, `/etc/pd10-speaker-gain`, komunikat `Glosnosc: %d/8`)
  - `current/payload/build-media.sh` i `current/payload/media/pd10-media.c` (zdjęcie `v/=4` dla MP3 + normalizacja `scale_alarm_sample` `/100` dla budzika `1..70%`)
  - Testy: `test-audio-driver.py`, `test-audio-control.py`, `test-hardware-keys.py`, `test-pcm-io.py`
- Zmiana:
  1. Rozszerzyć `"Speaker Playback Volume"` z `0..4` (co 25%) do `0..8` (co 12,5%) na udokumentowanych polach `(SRC2_2, SDM_GAIN ∈ {0x10 [-6 dB], 0x1e [0 dB]}, MT6329 SPK_VOL ∈ {0..5})` ze stałym krokiem 3 dB: `0/8` = mute (`SRC2_2=0`), `1/8..3/8` = `SPK_VOL 0..2 + SDM 0x10` (−18..−12 dB), `4/8` = `SPK_VOL 3 + SDM 0x10` (−9 dB, połowa skali ≈ obecny pułap), `5/8` = `SPK_VOL 4 + SDM 0x10` (−6 dB), `6/8..7/8` = `SPK_VOL 3..4 + SDM 0x1e` (−3..0 dB = pełny stock PD10 +12 dB), `8/8` = `SPK_VOL 5 + SDM 0x1e` (+3 dB zapasu w masce `0x07` `pd10-spk-policy.h`).
  2. W `volume_put()` stosować zmianę `SDM_GAIN`/`SRC2_2` na żywo wyłącznie gdy `a->profile_on` jest aktywne (z zachowaniem oryginalnego wpisu `a->undo` do pełnego rollbacku w `close_path()`) oraz obsłużyć w `hardware-keys.h` odczyt/zapis `0..8`.
  3. W `build-media.sh` / `pd10-media.c` wyłączyć domyślne dzielenie `v/=4` (`PD10_NATIVE_AUDIO_TEST_VOLUME=0`) i przeskalować `scale_alarm_sample()` z `/25` na `/100`, aby budzik offline (`1..70%`, domyślnie `25%`) zachował dotychczasową krzywą bez przesterowania.
- Weryfikacja:
  1. Host (GCC i Clang): `test-audio-driver.py`, `test-audio-control.py`, `test-hardware-keys.py`, `test-pcm-io.py` oraz `python3 tools/pd10-quality.py`.
  2. PD10: odsłuch `0/8..8/8` klawiszami `VOL+/VOL-` podczas MP3 (`0/8` cisza, `3/8–4/8` ≈ dawne `4/4`, `7/8–8/8` ~2× głośniej bez przesteru), kontrola STOP/rollbacku i budzika offline.
