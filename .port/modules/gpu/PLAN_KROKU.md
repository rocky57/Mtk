# Plan 1 kroku (gpu)
- Hipoteza: Wklejony błąd `/tmp/tmp.KcAzcUQOPY/payload/emmc/test-emmc.py:149` pochodzi jeszcze z runu przed `710f88f` (na `HEAD` `710f88f` asercja przechodzi: indeksy `[20082, 21439, 21562, 23220]`). Jedyną pozostałą blokadą w pipeline slim Recovery (`PD10_SGX_RECOVERY_SLIM=1`) jest `preflight.py --archive` -> `make-system.py:expected_tree()`, który bezwarunkowo wymaga `bin/pd10-media`.
- Zakres: `current/payload/emmc/make-system.py` (`expected_tree`), `current/payload/cache/preflight.py`, `current/payload/module/test-sgx-policy.py`.
- Zmiana:
  1. Dodać parametr `allow_slim_sgx=False` w `expected_tree()` (eMMC nadal wymaga `bin/pd10-media`; slim SGX Recovery wymaga `bin/pd10-sgx-test` i `lib/pd10/drm.ko`).
  2. W `preflight.py --archive` przekazywać `allow_slim_sgx=(os.environ.get('PD10_SGX_RECOVERY_SLIM')=='1')`.
  3. Pokryć oba warianty (odrzucenie domyślne + PASS dla slim) w `test-sgx-policy.py`, zacommitować i wypchnąć na `main`.
- Weryfikacja:
  1. Host: `test-sgx-policy.py` (GCC/Clang), `test-recovery-mode.py`, indeksy `test-emmc.py:149` — już PASS lokalnie.
  2. CI: zielony `build-recovery.yml` (Etap 4a+4b `<= 6 291 456 B`) i `build-pd10.yml` (`CONFIG_DRM=n`).
