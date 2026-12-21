# Plan 1 kroku: gpu (weryfikacja PD10_SGX_PAT_TRIANGLE i przygotowanie 3D VDM/TA)
- Hipoteza: `PD10_SGX_PAT_TRIANGLE` został dodany do `pd10-sgx-uapi.h`, `pd10-sgx-probe.c` oraz `sgx-ui.h` (preset 4), ale nie przeszedł jeszcze lokalnej bramki jakości (`pd10-quality.py`) ani weryfikacji na urządzeniu PD10.
- Zakres: `current/payload/home/test-sgx-ui.py` (pokrycie 4. presetu `PD10_SGX_PAT_TRIANGLE`), `tools/pd10-quality.py`, `git diff --check`.
- Zmiana: dodać test 4. presetu w `test-sgx-ui.py` oraz uruchomić pełną bramkę `python3 tools/pd10-quality.py`.
- Weryfikacja lokalna: `python3 tools/pd10-quality.py` (wszystkie testy UI i polityki SGX PASS) oraz `git diff --check`.
- Weryfikacja na PD10: na ekranie „GPU SGX531 (TEST)” 4. preset („WZOR”) renderuje wzór `PD10_SGX_PAT_TRIANGLE` bez błędów `BIF_FAULT` (`BIF=00008000/00000000`, `IRQ=1`).
