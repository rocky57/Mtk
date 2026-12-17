# Modul: logging
- Etap: wdrozenie eksportu logow kernela, pstore i diagnostyki na SD (przed testem na PD10)
- Slowa kluczowe logow: pstore,ramoops,kmsg,dmesg,mmc,sdcard,sync
- Ostatni dzialajacy punkt: `pstore`/`ramoops@1f500000` montowany w `init`, eksport audio do `SD/PD10-Logs/` dziala
- Ostatnia zmiana:
  - `current/payload/init`: zapisuje `BOOT_TAG` (8 hex z `boot_id`) do `/run/pd10/boot-id.txt`, scala `/run/pd10/previous/*` (`pstore`) do `/run/pd10/pstore-previous.txt` (bez bajtow NUL, limit 256 KiB) i uruchamia `klog_worker` (co 10 s atomowo zapisuje `dmesg` do `/run/pd10/kernel-boot.log`, limit 256 KiB).
  - `current/payload/usb-storage.sh`: dodano `export_kernel_logs()` zapisujace co 15 s (przy odpietym USB, pustym LUN i markerze `PD10-LOG.OK`) wszystkie dozwolone, niesekretne logi per boot do `/mnt/logcard/PD10-Logs/boot-<BOOT_TAG>/` w transakcji RO->RW->sync->umount->CID-lock->RO.
  - `current/payload/storage/test-sd-kernel-export.py`: testy regresji hosta (10 scenariuszy).
- Oczekiwane na urzadzeniu: po odlaczeniu kabla USB (z karta SD posiadajaca `PD10-LOG.OK` = `PD10-LOG-CARD`) na karcie pojawia sie katalog `PD10-Logs/boot-<8hex>/` z ciaglym `kernel-boot.log`, `pstore-previous.txt` (po crashu) oraz logami diagnostycznymi, bez naruszenia USB Mass Storage.
- Nastepny krok: uruchomic na PD10 (Recovery RAM), sprawdzic zawartosc `PD10-Logs/boot-<8hex>/` i `/run/pd10/sd-kernel-export.txt` oraz zweryfikowac zachowanie po wymuszonym restarcie/crashu (`pstore-previous.txt`).
