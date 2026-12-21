# Modul: ota
- Etap: Poprawka losowego wyścigu `child.pid` w `test-storage.py` blokującego CI dla buildu z przyspieszonym eMMC OTA RECOVERY
- Slowa kluczowe logow: ota,emmc,mmcblk0,c1220000,mbr_lba,recovery,kexec,sha256,nanonet
- Ostatni dzialajacy punkt: patch przyspieszający eMMC OTA RECOVERY (`pd10-extra-mmc.c`, `pd10-emmc-state.h`, `ota-github.h`, `nano-net.c`) gotowy; CI zatrzymało się na pre-existing race condition w `test-storage.py:48`.
- Ostatnia zmiana: w `current/payload/storage/test-storage.py` `child.py` zapisuje `child.pid` atomowo (`with open(tmp)` + `os.replace`), a rodzic czeka na poprawną liczbę PID zamiast samego `pidfile.exists()`.
- Oczekiwane w CI i na PD10: zielony build `build-recovery.yml`, po wgraniu zapis + readback SHA-256 obrazu 5 MiB przez OTA RECOVERY w ~15–25 s oraz logi Etapu 4f GPU w SMB.
- Nastepny krok: commit + push -> build CI -> wgranie nowego obrazu Recovery -> weryfikacja Etapu 4f GPU i szybkiego OTA.
