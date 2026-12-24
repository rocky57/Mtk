# Plan kroku — sgx_ta (po boot-7f212433 / b208-cdd464f)
- Hipoteza: `b208` potwierdził pełne przejście całego potoku bez zawieszenia: `STATE` (`0x4c0c`) → `DRAW` (`s[2..7]`) → `FLUSH` (`0x5404`) → `END` (`0x580c`, `EVENT=80002000`, `clkstat=00000008`). Mimo to `bbox=000001ff/000001ff` i `POOL_NONZERO=0` — czyli `MTE` odrzuca trójkąt (np. przez przestrzeń współrzędnych `screen [0..64]` vs `NDC [-1..1]`, albo bit cull/clip w `s[0]`, albo `idx` winding).
- Zakres/plik/funkcja: `current/payload/gpu/pd10-sgx-test.c` (`prepare_ta()`, zamiana `TA_PROBE`).
- Zmiana (bez zmian w kernelu): zastąpić `STOP=FLUSH`/`END_ONLY` dwoma krótkimi testami wierzchołków/indeksów na pełnym strumieniu (`STATE→DRAW→FLUSH→END`), z odczytem `POOL_NONZERO`:
  1. `TEST=NDC`: `TA_VERTICES = {(-1,-1,0.5,1), (1,-1,0.5,1), (-1,1,0.5,1)}` (sprawdza, czy MTE oczekuje współrzędnych clip-space zamiast ekranowych `8..56`).
  2. `TEST=NDC_012`: te same wierzchołki NDC + `TA_INDICES = {0,1,2}` + `s[0]=0x90c1` (wyklucza culling/winding).
- Weryfikacja (host): `python3 current/payload/module/test-sgx-policy.py` i `git diff --check`.
- Weryfikacja (PD10): sprawdzić `TA_PROBE TEST=NDC` i `TEST=NDC_012` (`POOL_NONZERO`) w `sgx-ta.txt` oraz `bbox=` w `TA_REGS post:` w `kernel-boot.log`.
