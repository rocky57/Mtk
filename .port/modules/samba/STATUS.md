# Modul: samba
- Etap: Krok 2+3 — poprawka krytycznego opkodu `SMB2 WRITE` (`0x0008` -> `0x0009`), domyślny udział `\\pliki\Dane\PD10\Logs` bez `.local`, cache DNS/mDNS oraz diagnostyka `dial`/`sec`/`sf`/`user` (gotowe do testu na PD10)
- Slowa kluczowe logow: smb,samba,pliki,mdns,upload,nano-net,wlan
- Ostatni dzialajacy punkt: w `PD10-USB-20261220-114833.log` (`BOOT_ID=e0cce2fa`, `v32.21`) na `\\pliki\Dane\PD10\Logs` zadziałały już: DNS, TCP, `NEGOTIATE`, `SESSION_SETUP` (NTLMv2), `TREE_CONNECT`, `mkdir_p` i `CREATE` (`power.txt`), ale `SMB2 WRITE` zwracało `op=write st=c0000022 err=0` przez błędny opkod `0x0008` (`SMB2 READ`).
- Ostatnia zmiana: poprawiono opkod `SMB2 WRITE` z `0x0008` na `0x0009` (`SMB2_CMD_WRITE`) i dodano stałe `SMB2_CMD_*` w `smb-upload.h`; poprawiono `test-smb-upload.py` (oczekuje `0x0009`, odrzuca `0x0008` z `0xC0000022`, 16-bajtowa odpowiedź `SMB2 WRITE`); zachowano domyślny udział `\\pliki\Dane\PD10\Logs` bez `.local`, cache IP i diagnostykę `dial`/`sec`/`sf`/`user`.
- Oczekiwane na urzadzeniu: pełny zapis niepustych logów (`power.txt`, `sgx-probe.txt`, ..., `kernel-boot.log`) do `\\pliki\Dane\PD10\Logs\boot-<id>\` i status `SMB LOGS OK: uploaded N files`.
- Nastepny krok: zbudować (GitHub Actions / CI), wgrać na PD10 i zweryfikować zawartość plików w `\\pliki\Dane\PD10\Logs\boot-<id>\`.
