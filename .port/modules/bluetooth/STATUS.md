# Status modułu: bluetooth (MT6620 / hci0 + A2DP SBC)

- **Zmieniono**:
  - `current/payload/media/pd10-media.c`: gdy `pcm_preemptible` i istnieje `/run/pd10/bt-a2dp.pcm`, `pcm()` otwiera FIFO raz jako `sink->fd` (zamiast `/dev/snd/pcmC0D0p`), a `pcm_write()` pisze bezpośrednio do `sink->fd` bez `ioctl(WRITEI_FRAMES)` i bez wielokrotnego `open`/`close`.
- **Oczekiwane na urządzeniu**: radio lokalne i muzyka nie kończą się już błędem `OPEN errno=16 (Device or resource busy)` przy połączonym głośniku BT, tylko odtwarzają dźwięk przez A2DP SBC.
- **Następny krok**: `python3 tools/pd10-quality.py` → commit → build CI → OTA → test radia na PD10 z fizycznym głośnikiem BT.
