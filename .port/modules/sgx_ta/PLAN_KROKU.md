# Plan kroku — sgx_ta (po boot-43b77132 / b203-18530fd)
- Hipoteza: `TA_SUBMIT=PASS` i `pds_pc=0000580c` dla obu wartości `s[0]` (`0xd4c1` i `0x90c1`), ale skan `0x1b000..0x320000` wykazał tylko **7 niezerowych słów** (`POOL_NONZERO=0/786432`, `FIRST=0001d000/02000000`, `PSG[15]=02001002`), więc 5 niezerowych słów zapisanych przez sprzęt leży poza sprawdzonymi wycinkami (`STATE/CTRL/PSG/TPC`) albo problem leży przed rasteryzacją trójkąta (np. deskryptor DPM / `TPC`).
- Zakres/plik/funkcja: `current/payload/gpu/pd10-sgx-test.c` (sekcja `TA_OUT` / `TA_OUT2`, linie ~788–833).
- Zmiana:
  1. W pętli skanu `0x1b000..TA_BYTES` wypisać dokładnie wszystkie niezerowe pary `off=val` (limit np. 16 słów) w linii `TA_OUT NZ=...`.
  2. Wypisać deskryptor DPM `0x10000..0x1003b` (`TA_OUT DESC=...`) po `TA_SUBMIT`, aby sprawdzić, czy DPM w ogóle przydzielił jakiekolwiek strony z puli.
  3. Zastąpić zbędny już test A/B `TA_OUT2 S0=90c1` krótszym testem bez zmiany `s[0]` lub sprawdzić bit `PSG[15]` po wyczyszczeniu `0x1d000..0x1dfff`.
- Weryfikacja (host): `python3 current/payload/module/test-sgx-policy.py` i `git diff --check`.
- Weryfikacja (PD10): nowe `sgx-ta.txt` powinno pokazać pełne 7 niezerowych słów z `0x1b000..0x320000` oraz stan liczników stron w `TA_OUT DESC=...`.
