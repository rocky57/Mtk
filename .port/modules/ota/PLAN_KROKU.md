# Plan 1 kroku: ota (naprawa tokenu ID skrzynki ota-action + eksport ota-status.txt do SMB)
- Hipoteza: Ekran dotykowy tabletu dostaje „Brak odpowiedzi z usługi nano-net”, bo `current/payload/home/ota-ui.h:46` generuje `ota_ui_id` z myślnikiem (`"u%lu-%u"`), podczas gdy `nano-net.c:194` `alarm_action_token()` akceptuje wyłącznie `[A-Za-z0-9_]` i po cichu odrzuca żądanie (panel Web `http://<ip>:8080` nie używa tej skrzynki, więc działa od razu).
- Zakres: `current/payload/home/ota-ui.h`, `current/payload/home/test-ota-ui.py`, `current/payload/nanonet/smb-upload.h`.
- Zmiana 1 (`ota-ui.h:46`): zmienić `"u%lu-%u"` na `"u%lu_%u"`, aby `ota_ui_id` zawsze spełniał `alarm_action_token()`.
- Zmiana 2 (`test-ota-ui.py`): dodać twardą asercję sprawdzającą, że każdy znak `ota_ui_id` spełnia `isalnum(c) || c == '_'` (ochrona przed powrotem błędu).
- Zmiana 3 (`smb-upload.h`): dopisać `"ota-status.txt"` do białej listy niesekretnych logów SMB, aby statusy OTA trafiały automatycznie na `\\pliki\Dane\PD10\Logs\boot-*\ota-status.txt`.
- Weryfikacja lokalna: `test-ota-ui.py` (`cc` + `clang`), `test-smb-upload.py`, `test-ota-github.py`, `git diff --check`.
- Weryfikacja na PD10: z przeglądarki (`http://<ip>:8080`) zainstalować nowy build przez `Zainstaluj pełny RECOVERY (eMMC)` bez kabla USB, a po restarcie potwierdzić działanie przycisków OTA także bezpośrednio z ekranu dotykowego tabletu.
