# Plan kroku: youtube (User-Agent + ca_file TLS + media-video.log + ostre miniatury YT)

- Hipoteza (`boot-286542ef`, `b427-7b34a23`):
  1. Odtwarzacz nie odtworzył filmu: `yt-status.txt` potwierdza `Odtwarzanie lokalne (vcodec MDP)`, lecz `pd10-video.c:413` wysyła sztywne `User-Agent: PD10-Media/1.0` zamiast dopasowanego `ANDROID_VR`/`IOS` z `nano-net.c:1810-1818` (`HTTP 403` na `googlevideo.com`) i nie przekazuje `ca_file=/etc/ssl/certs/ca-certificates.crt` do mbedTLS; brak logu `stderr` (`media-video.log`), a „Wróć” nadpisywało `media-state.txt` tekstem `Zatrzymano`.
  2. Rozmazane obrazki w YouTube: w `pd10-photo.h:123-168` ścieżka `RGB888 -> I420 4:2:0 -> MDP RGB565 -> RGB888` dla małych miniatur `mqdefault.jpg` (`320x180`) wyrzucała 75% rozdzielczości chromy i podwójnie przeskalowywała obraz (`320x180 -> 1024x576 -> 490x124 -> 980x248`).
- Zakres: `current/payload/media/pd10-video.c`, `current/payload/media/pd10-photo.h`, `current/payload/nanonet/media-hub.h`, `current/payload/nanonet/nano-net.c`, `current/payload/nanonet/smb-upload.h`.
- Zmiana (1 krok):
  1. `pd10-video.c`: dodać `--ua` (domyślnie dla `owner=yt` dopasowany `ANDROID_VR` UA), przekazać `ca_file=/etc/ssl/certs/ca-certificates.crt`, ustawić `av_log_set_level(AV_LOG_WARNING)` i logować otwarcie/kodek/błąd na `stderr` (bez sekretów).
  2. `media-hub.h` + `smb-upload.h`: przekierować `stderr` dziecka `pd10-video` do `/run/pd10/media-video.log` (eksportowanego po SMB) i nie kasować `STATE=ERROR` przy ręcznym `stop`.
  3. `pd10-photo.h`: usunąć stratną konwersję `RGB888 -> I420 4:2:0 -> MDP RGB565 -> RGB888` z dekodera zdjęć JPEG (zostawić pełne, ostre RGB888 `photo_row()`; MDP HW zostaje dla natywnego YUV420 w `pd10-video` i `XR24` w `drm_kms`).
  4. `nano-net.c` (`yt_fetch_thumb_slot`): dla slotu Hero próbować najpierw `maxresdefault.jpg` (`1280x720`, 16:9 bez czarnych pasów) z fallbackiem na `mqdefault.jpg`.
- Weryfikacja: host `test-vcodec-media.py` (`gcc` & `clang`), `test-yt-client.py`; PD10: ostre miniatury YT, start obrazu/dźwięku w `pd10-video` (albo dokładny błąd HTTP/TLS w `media-video.log`).
