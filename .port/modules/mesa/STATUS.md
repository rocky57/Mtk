# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-4aa1a940`, `b459-14899ea`)**:
  - `sa=00ff00/00ff00/00ff00/00ff00` — sentinele w `uCol.a` zostały prawdopodobnie wycięte przez NIR na celach bez alfy (`RG16`/`XR24`).
- **Zmieniono**:
  - `current/payload/home/mesa-gl.h`: przeniesiono znaczniki macierzy z `uCol.a` do żywego kanału `uCol.r` (`0.125f`, `0.25f`, `0.5f`, `0.75f`).
  - `current/payload/mesa/build-mesa.sh`: zaktualizowano sentinele (`0x3e800000->1`, `0x3f000000->2`, `0x3f400000->3`) i dodano jednorazowy log `[sgx_ht_sa] mode=%d pds0=... pds1=...` per tryb.
- **Oczekiwane na urządzeniu**: wpisy `[sgx_ht_sa] mode=1..3` i wynik `sa=...` w `home.txt`.
- **Następny krok**: commit → build CI → OTA → odczyt `[sgx_ht_sa]` i `sa=...` na PD10.
