# Status modułu: youtube (generyczny odtwarzacz pd10-video + miniatury)

- **Ostatni test sprzętowy (`boot-286542ef`, `b427-7b34a23`)**:
  - `yt-status.txt`: `Odtwarzanie lokalne (vcodec MDP)` — `nano-net` poprawnie rozwiązał strumień i uruchomił `pd10-video`, ale film nie ruszył (brak logu `stderr`, sztywne `User-Agent: PD10-Media/1.0`, brak `ca_file` dla mbedTLS, nadpisywanie `STATE=ERROR` przez „Wróć”).
  - Miniatury YouTube były rozmazane z powodu stratnej pętli `RGB888 -> I420 4:2:0 -> MDP RGB565 -> RGB888` w `pd10-photo.h` oraz małego `mqdefault.jpg` na karcie Hero.
- **Zmieniono**:
  - `current/payload/media/pd10-video.c`: `--ua` (domyślnie dopasowany `ANDROID_VR` UA dla `owner=yt`), `ca_file=/etc/ssl/certs/ca-certificates.crt`, `av_log_set_level(AV_LOG_WARNING)` i logowanie błędów `open_input`/`find_stream_info` na `stderr`.
  - `current/payload/nanonet/media-hub.h` + `current/payload/nanonet/smb-upload.h`: przekierowanie `stderr` procesu `pd10-video` do `/run/pd10/media-video.log` (eksportowanego po SMB obok `sd-health.txt` i `sd-check-status.txt`); `media_hub_stop()` nie nadpisuje `STATE=ERROR`.
  - `current/payload/media/pd10-photo.h`: usunięto stratną ścieżkę JPEG przez `I420 4:2:0 + MDP RGB565` (przywrócono ostre pełne RGB888 `photo_row()`).
  - `current/payload/nanonet/nano-net.c`: karta Hero próbuje najpierw `maxresdefault.jpg` (1280×720) z fallbackiem na `mqdefault.jpg`.
- **Oczekiwane na urządzeniu**: ostre miniatury YouTube, start wideo/audio w `pd10-video` (albo jednoznaczna diagnostyka TLS/HTTP w `media-video.log`).
- **Następny krok**: commit → build CI → Full eMMC OTA → weryfikacja na PD10.
