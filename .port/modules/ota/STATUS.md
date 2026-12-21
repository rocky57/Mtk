# Modul: ota
- Etap: Poprawka tokenu skrzynki `ota-action` (`u<pid>_<seq>` zgodny z `alarm_action_token()`) + eksport `ota-status.txt` do SMB (przed testem CI + PD10 OTA)
- Slowa kluczowe logow: ota,emmc,mmcblk0,c1220000,mbr_lba,recovery,kexec,sha256,nanonet
- Ostatni dzialajacy punkt: `64f39f9` (Opcja A wdrożona i wgrana na PD10 w `boot-e110d53a`; Web UI omija skrzynkę `ota-action`).
- Ostatnia zmiana: w `ota-ui.h:46` zmieniono `u%lu-%u` na `u%lu_%u`, w `test-ota-ui.py` dodano asercję `[A-Za-z0-9_]` dla `ota_ui_id`, a w `smb-upload.h` dopisano `ota-status.txt` do białej listy SMB.
- Oczekiwane na urzadzeniu: po wgraniu tego buildu przez Web UI (`Zainstaluj pełny RECOVERY (eMMC)`, bez kabla USB!) przyciski OTA na ekranie dotykowym tabletu odpowiadają `QUEUED` i status pojawia się w `\\pliki\Dane\PD10\Logs\boot-*\ota-status.txt`.
- Nastepny krok: commit + push (razem z gotowym Etapem 4e-2 GPU) -> build CI -> instalacja bez kabla przez Web UI -> weryfikacja logów Etapu 4e-2 z SMB.
