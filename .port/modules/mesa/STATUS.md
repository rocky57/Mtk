# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-73111549`, `b461-dc7333e`)**:
  - Wszystkie 4 tryby `DOUTD` (`[sgx_ht_sa] mode=1..3`) dały `sa=00ff00/00ff00/00ff00/00ff00`, co dowodzi że `DOUTD` nie zapisuje `sa` na SGX531 (`fuv=817e00` bez SA działa idealnie).
- **Zmieniono**:
  - `current/payload/mesa/build-mesa.sh`: zastąpiono `DOUTD` w `sa_secondary()` (`sgx_frame530.c`) secondary shaderem USSE **`limm pa[base+i], #sa[i]`** (`0xfca00002`, `END=0x40000`) uruchamianym przez 1-wierszowy PDS `DOUTU_DS0 + HALT`.
  - `current/payload/home/mesa-gl.h`: usunięto tymczasową macierz `p_sa[4]`.
- **Oczekiwane na urządzeniu**: `[mesa-gl] verify fmt=0x36314752 ... grad=...(1) tex=...(1) ... ok=1` i `GPU_UI=1 DIRECT_KMS=1`!
- **Następny krok**: commit → build CI → OTA → weryfikacja `GPU_UI=1 DIRECT_KMS=1` na PD10.
