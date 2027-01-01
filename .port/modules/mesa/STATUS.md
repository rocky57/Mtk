# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-2b3d7a12`, `b448-0b59f3c`)**:
  - Shadery bez SA działają (`rop=1`, `rbl=1`, `traw=00ff00`), a wszystkie z SA czytają zera (`tex=000000`, `fsu=000000`, `fsc=0000ff`, `grad=081021`).
- **Zmieniono**:
  - `current/payload/mesa/build-mesa.sh`: dodano patch na `sa_secondary()` w `sgx_frame530.c` ustawiający `(1u << 25) | (((cnt - 1) & 3u) << 22)` w słowie kontrolnym `DOUTD` (SGX531 SA DMA).
- **Oczekiwane na urządzeniu**: `[mesa-gl] verify fmt=0x36314752 ... grad=...(1) tex=...(1) ... ok=1` w `home.txt` i `GPU_UI=1 DIRECT_KMS=1` w `sgx-nano-home.txt`.
- **Następny krok**: commit → build CI → OTA → weryfikacja `ok=1` i `GPU_UI=1` na PD10.
