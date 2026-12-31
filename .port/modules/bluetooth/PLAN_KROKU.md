# Plan kroku: bluetooth (A2DP + SBC audio na PD10)

- **Cel**: Pełne odtwarzanie dźwięku (muzyka, YouTube, `pd10-media`/`pd10-video`) na podłączonym głośniku Bluetooth przez A2DP bez ciężkiego `bluetoothd`/BlueZ (limit Recovery `6 291 456 B`).
- **Zakres**:
  1. `current/payload/home/bt-ui.h`: pełna sygnalizacja AVDTP (`DISCOVER` → `GET_CAPABILITIES` → `SET_CONFIGURATION` SBC 48/44.1 kHz → `OPEN` → drugi socket L2CAP `PSM 0x0019` Media → `START`) oraz keepalive.
  2. `current/payload/home/bt-a2dp-sbc.h` (nowy lekki nagłówek w czystym C): enkoder SBC + pakowanie RTP/SBC (`12 B` RTP + `1 B` SBC header + ramki SBC), czytający PCM S16LE stereo z FIFO `/run/pd10/bt-a2dp.pcm` i wysyłający na kanał L2CAP Media z pacingiem.
  3. `current/payload/media/pd10-media.c` + `pd10-video.c`: gdy istnieje `/run/pd10/bt-a2dp.pcm`, kierować PCM do FIFO A2DP zamiast lokalnego `/dev/snd/pcmC0D0p` (z zachowaniem priorytetu alarmu offline na głośnik lokalny).
- **Weryfikacja**: `test-gpu-dl.py`, `test-pcm-io.py`, `test-vcodec-media.py`, a na PD10 połączenie z głośnikiem BT i odtwarzanie muzyki/YouTube.
