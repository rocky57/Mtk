# Modul: ota
- Etap: Wdrożono Etap 1 — trwałe A/B Delta-OTA na eMMC (`/var/lib/pd10-ota/slot-{a,b}` + auto-rollback po 2 nieudanych bootach w `emmc/init`) oraz szybki transport SMB2 LAN (`\\pliki\Dane\PD10\OTA`) dla binarek, bibliotek Mesa `.so` i `recovery.img`.
- Slowa kluczowe logow: ota,emmc,mmcblk0,c1220000,mbr_lba,recovery,sha256,nanonet,smb
- Ostatni dzialajacy punkt: hostowe testy regresji `test-smb-ota.py`, `test-ota-github.py`, `test-smb-upload.py` PASS (SMB2 READ multi-chunk, eMMC A/B slot flip, SHA-256 tamper rejection, SMB Recovery flash z EXT_CSD + readback).
- Ostatnia zmiana: `smb-upload.h` (`SMB2_CMD_READ` + `smb_fetch_file`), `ota-github.h` (Mesa `.so` whitelist + `ota_persist_emmc_slot` + `ota_smb_run`/`ota_smb_flash_recovery`), `nano-net.c` (`smb_ota_share` + 3 akcje SMB OTA), `emmc/init`, `init`, `tools/publish-smb-ota.py`.
- Oczekiwane na urzadzeniu: aktualizacja `.so`/`.ko`/`nano-home` z `\\pliki\Dane\PD10\OTA` w kilka sekund z zapisem w eMMC `slot-a/b` oraz auto-rollbackiem przy awarii startu.
- Nastepny krok: opublikować artefakty przez `tools/publish-smb-ota.py` do `/Volumes/Dane/PD10/OTA` i przetestować SMB OTA na PD10.
