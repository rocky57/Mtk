# Plan 1 kroku: ota (naprawa wyścigu `child.pid` w `test-storage.py`)
- Hipoteza: W [test-storage.py](current/payload/storage/test-storage.py#L41-L48) `child.py` tworzy `child.pid` przez `open(sys.argv[1],"w").write(...)` (nieatomowo, bez zamknięcia/flush przed `sleep(90)`), a rodzic kończy pętlę po samym `pidfile.exists()`, odczytując pusty plik `''` i rzucając `ValueError: invalid literal for int() with base 10: ''` (błąd nie jest związany ze zmianą eMMC/OTA — to losowy wyścig w teście CI).
- Zakres: `current/payload/storage/test-storage.py` (linie 41–48).
- Zmiana 1: w `child.py` zapisać PID do `sys.argv[1]+".tmp"` w bloku `with open(...)` i opublikować atomowo przez `os.replace(tmp, sys.argv[1])` przed `time.sleep(90)`.
- Zmiana 2: w pętli rodzica czekać na `(pidfile.exists() and pidfile.read_text().strip().isdigit())` zamiast samego `pidfile.exists()`.
- Weryfikacja lokalna: 10× uruchomienie `python3 current/payload/storage/test-storage.py` + `git diff --check`.
- Weryfikacja CI: ponowny run `build-recovery.yml` przechodzi `test-storage.py` bez wyścigu.
