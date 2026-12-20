# Modul: logging
- Etap: poprawka kolejności, buforowania i limitu czasu eksportu SD + widoczność statusu SD i SGX na USB CDC ACM (przed testem na PD10)
- Slowa kluczowe logow: pstore,ramoops,kmsg,dmesg,mmc,sdcard,sync
- Ostatni dzialajacy punkt: `pstore`/`ramoops@1f500000` montowany w `init`, eksport audio i RAM logów działa; na SD duży `kernel-boot.log` (256 KiB) kopiowany jako pierwszy z timeoutem 15 s potrafił ginąć (`Killed`) zanim zapisały się małe logi.
- Ostatnia zmiana:
  - `current/payload/usb-storage.sh`: `klog_log_signature()` zapisuje snapshot strumieniem `head -c` i liczy lekki skrót w `awk` (bez ładowania ~300 KiB do zmiennej BusyBox `ash`); `klog_copy_logs()` kopiuje najpierw małe `$klog_diag_files` (w tym `smb-log-status.txt` i `sgx-probe.txt`, timeout 15 s), a na końcu `$klog_large_files` (`pstore-previous.txt`, `kernel-boot.log`, timeout 45 s).
  - `current/payload/init`: dodano `/run/pd10/sd-kernel-export.txt` i `/run/pd10/sgx-probe.txt` do diagnostyki USB CDC ACM.
  - `current/payload/storage/test-sd-kernel-export.py`: weryfikacja kolejności kopiowania (małe przed `kernel-boot.log`) i eksportu `smb-log-status.txt`.
- Oczekiwane na urzadzeniu: po odpięciu USB (>15 s) w `SD/PD10-Logs/boot-<id>/` od razu pojawiają się świeże `sgx-probe.txt`, `smb-log-status.txt`, `stages.txt` i pełny `kernel-boot.log` bez `Killed`, a po podpięciu USB widać `SD KERNEL LOG V1 ...` i `SGX_PROBE_DT=PRESENT` na CDC ACM.
- Nastepny krok: zbudować (już z tagiem builda w nazwie `.img`), wgrać na PD10, odpiąć USB na 20 s i zweryfikować pliki na SD oraz zapis na Sambie (`\\pliki\Dane\PD10\Logs`).
