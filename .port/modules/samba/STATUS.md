# Modul: samba
- Etap: Krok 1 — mniejsze chunki 8 KiB, `TCP_NODELAY`, jednobuforowy `SMB2 WRITE`, małe logi najpierw i zachowanie błędu `WRITE` (przed testem na PD10)
- Slowa kluczowe logow: smb,samba,pliki,mdns,upload,nano-net,wlan
- Ostatni dzialajacy punkt: na PD10 połączenie SMB2, logowanie, `mkdir` i `CREATE` działają na `\\pliki.local\Dane\PD10\Logs`, ale `kernel-boot.log` (~250 KiB) jako pierwszy plik zawodził w `WRITE` (0 B) i przerywał resztę plików.
- Ostatnia zmiana: w `smb-upload.h` zmniejszono `SMB_CHUNK_BYTES` z `32768U` do `8192U`, dodano `TCP_NODELAY` i timeout 12 s, połączono nagłówek+body `smb2_rpc()` w jeden `send()`, przeniesiono `small[]` przed `large[]`, pominięto pliki 0 B (`n <= 0`), zachowano `last_op`/`last_status`/`last_errno`/`off/len` przed `smb2_close()`; w `nano-net.c` wydłużono `alarm(45)` do `alarm(90)` i rozszerzono `test-smb-upload.py`.
- Oczekiwane na urzadzeniu: w `\\pliki.local\Dane\PD10\Logs\boot-<id>` pojawiają się niepuste małe logi (`sgx-probe.txt`, `power.txt`, `stages.txt`, `wlan-status.txt`, ...) oraz pełny `kernel-boot.log`; przy ewentualnym błędzie `smb-log-status.txt` (UI SMB / Web / USB) pokaże dokładny plik, offset, `op=`, `st=` i `err=`.
- Nastepny krok: zbudować i przetestować na PD10; w razie błędu `op=`/`st=`/`err=` zaplanować Krok 2 na podstawie dokładnej przyczyny.
