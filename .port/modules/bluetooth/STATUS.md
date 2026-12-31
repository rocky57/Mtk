# Status modułu: bluetooth (MT6620 / hci0 + A2DP SBC)

- **Zmieniono**:
  - `current/payload/home/bt-a2dp-sbc.h`: dodano lekki enkoder SBC w czystym C (48 kHz stereo, 16 bloków, 8 pasm, bitpool=35) + nadajnik RTP/L2CAP czytający PCM z `/run/pd10/bt-a2dp.pcm`.
  - `current/payload/home/bt-ui.h`: pełna sygnalizacja AVDTP (`DISCOVER` → `SET_CONFIGURATION` SBC → `OPEN` → L2CAP Media `PSM 0x0019` → `START`) i uruchomienie `bt_a2dp_stream_loop()`.
  - `current/payload/media/pd10-media.c`: przekierowanie PCM z muzyki/radia (`pcm_preemptible`) do `/run/pd10/bt-a2dp.pcm` gdy aktywne jest połączenie A2DP (alarm offline nadal gra na głośniku lokalnym).
- **Oczekiwane na urządzeniu**: po kliknięciu `POŁĄCZ` na głośniku BT status zmienia się na `Polaczono A2DP SBC (...)`, a muzyka/radio z `pd10-media` grają na głośniku Bluetooth.
- **Następny krok**: commit → build CI → OTA → test z fizycznym głośnikiem BT na PD10 (oraz ewentualne dopięcie `pd10-video.c` dla wideo/YouTube).
