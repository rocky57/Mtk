# Plan 1 kroku (audio)
- Hipoteza: W `pd10-media.c:174` pojedyncze wywołanie `mpg123_read(m, buf, 65536, &bytes)` czyta z karty SD (PIO) i dekoduje naraz ~371 ms audio (`--with-cpu=generic`, `-Os`), podczas gdy cały bufor ALSA w `pd10-pcm-resample.h:10` ma tylko `2048` klatek (`42,67 ms` przy `HZ=100` / `10 ms` poll). Każdy blok `65536 B` przekraczający zapas bufora wywołuje `EPIPE` XRUN i `SNDRV_PCM_IOCTL_PREPARE` (`amp_on` -> `msleep(55)` + `msleep(25)`), dając rwące/spowolnione odtwarzanie; dodatkowo pętla `media-worker.sh` ma `$BB sleep 1` (1–2 s opóźnienia na przyciski).
- Zakres: `current/payload/media/pd10-media.c` (rozmiar chunka `mpg123_read`), `current/payload/media/pd10-pcm-resample.h` (`PD10_PCM_BUFFER`, 32-bit interpolacja bez `int64_t` division), `current/payload/media-worker.sh` (opcjonalnie krótszy interwał reakcji) i powiązane testy (`test-resample.c`, `test-media.py`, `test-pcm-io.py`).
- Zmiana:
  1. W `pd10-media.c` zmniejszyć chunk `mpg123_read()` przy odtwarzaniu z `65536 B` (~371 ms) do `4096 B` (~23 ms), aby podawać ramki do ALSA w porcjach mniejszych niż bufor.
  2. W `pd10-pcm-resample.h` zwiększyć `PD10_PCM_BUFFER` z `2048` (`42,67 ms`) do `3072` klatek (`12288 B` = `MAX_BYTES` w `pd10-audio-native.c` -> `64 ms` zapasu) i zastąpić 64-bitowe dzielenie `delta*phase/PD10_PCM_RATE` arytmetyką 32-bitową.
  3. Jeśli objawem jest jednak samo zwolnione tempo/niski ton (nie rwanie ani lag UI), zmierzyć `LAST_ACTIVE_RATE CURSOR_BPS` vs `EXPECTED_BPS` podczas grania MP3 i przełączyć profil na `44100 Hz` (`AFE_DAC_CON1=0x80009`, `SRC2_1=0x73000603` jak w stock Android).
- Weryfikacja:
  1. Host: `test-resample.c`, `test-pcm-io.py`, `test-media.py` (GCC i Clang).
  2. PD10: płynne odtwarzanie MP3 z SD, `XRUNS=0` i `CURSOR_BPS ≈ EXPECTED_BPS` w `/sys/bus/platform/devices/c2071000.audio-diag/audio_diagnostics`.
