# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-3a3fa2e6`, `b462-78d4a53`)**:
  - `limm` na banku `2` (`0xfca00002u`, `pa`) w `sa_secondary()` nadal zostawiło `fsc=ff00ff` i `fsu=00ff00`.
- **Zmieniono**:
  - `current/payload/mesa/build-mesa.sh`: zmieniono bank docelowy `limm` w `sa_secondary()` z `0xfca00002u` (`pa`) na `0xfca00003u` (`sa`).
- **Oczekiwane na urządzeniu**: `[mesa-gl] verify fmt=0x36314752 ... grad=...(1) tex=...(1) ... ok=1` i `GPU_UI=1 DIRECT_KMS=1`!
- **Następny krok**: commit → build CI → OTA → weryfikacja `GPU_UI=1 DIRECT_KMS=1` na PD10.
