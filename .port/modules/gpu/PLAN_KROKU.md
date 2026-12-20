# Plan 1 kroku (gpu)
- Hipoteza: `boot-16dd9c2c` z Downloads jest identyczny co do bajtu z poprzednim bootem Etapu 3b (`866d79a`, `[8.482801]` `BIF_DIR=0403d000`, brak `DRM_MODULE`/`STAGE4B_DRM`), więc nowy Recovery Etapu 4a+4b (`16d6e76`) zawiesza się na twardo przed zapisem logów na SD — dokładnie przy `T≈8.4s` (2–3s po `home-ready`/ekranie kalibracji), kiedy `pd10-sgx-probe` wykonuje nowy odczyt `readl(sgx + 0x0A0C)` (`USE_CODE_BASE0`) z zablokowanego zegarowo bloku USE (`CLKGATECTL=00000000`; w stockowym `pvrsrvkm.ko` `0x0A0C` nigdy nie jest czytany w tym stanie), co wiesza szynę AXI.
- Zakres: `current/payload/module/pd10-sgx-probe.c` (linie 752–753), `current/payload/init` (linie 580–602).
- Zmiana:
  1. Usunąć nowe odczyty MMIO `readl(sgx + SGX531_BIF_BANK0)` (`0x0D00`) i `readl(sgx + SGX531_USE_CODE_BASE0)` (`0x0A0C`) w `pd10-sgx-probe.c` (zostawić pola `0`, przywracając dokładnie sprawdzony w Etapie 3b zestaw rejestrów MMIO).
  2. Dodać krótkie znaczniki `note` przed/po `drm`, `pd10-sgx-probe` i `/bin/pd10-sgx-test` w `init`, żeby `stages.txt`/`pmsg0` jednoznacznie wskazywały etap.
- Weryfikacja:
  1. Host: `test-sgx-policy.py` (GCC/Clang), `sh -n current/payload/init`.
  2. PD10: brak zwiechy po kalibracji, nowy katalog `boot-*` na SD z `DRM_MODULE=LOADED`, `STAGE4B_DRM=1 DRM_MINOR=128`, `DRM_RENDER_TEST=PASS`.
