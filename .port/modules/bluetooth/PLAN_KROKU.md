# Plan kroku: bluetooth (A2DP + SBC audio w pd10-media.c)

- **Cel**: Naprawić błąd `RADIO PCM setup failed: stage=OPEN errno=16 (Device or resource busy)` przy aktywnym połączeniu A2DP (`/run/pd10/bt-a2dp.pcm`).
- **Hipoteza**: `pd10-media.c` przed `pcm_write()` zawsze otwiera lokalne `/dev/snd/pcmC0D0p` w `pcm_open()`, co przy zajętym urządzeniu ALSA zwraca `EBUSY (16)` i przerywa radio, zanim dźwięk trafi do `/run/pd10/bt-a2dp.pcm`. Ponadto otwieranie/zamykanie FIFO w każdym `pcm_write()` powoduje zbędne `EOF` po stronie `bt_a2dp_stream_loop()`.
- **Zakres**:
  1. `current/payload/media/pd10-media.c`: gdy `pcm_preemptible` i istnieje `/run/pd10/bt-a2dp.pcm`, otworzyć FIFO raz jako `sink->fd` (z `O_WRONLY | O_NONBLOCK | O_CLOEXEC`) zamiast `/dev/snd/pcmC0D0p`, a w `pcm_write()` pisać bezpośrednio do `sink->fd` (bez `ioctl(WRITEI_FRAMES)` i bez `open`/`close` w pętli).
- **Weryfikacja**: `python3 tools/pd10-quality.py` / `test-pcm-io.py`, a na PD10 uruchomienie radia przy połączonym głośniku BT.
