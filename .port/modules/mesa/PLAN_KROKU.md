# Plan kroku: mesa (boot-3a3fa2e6)

- **Hipoteza**: W `boot-3a3fa2e6` (`b462-78d4a53`) `sa_secondary()` z `limm` na banku `2` (`0xfca00002u`, `pa`) również zostawiło `fsc=ff00ff` i `fsu=00ff00`. W USSE `limm` bank docelowy `3` (`0xfca00003u`) to bezpośrednio bank `sa`, a `2` to `pa` — jeśli secondary task na SGX531 zapisuje SA przez `sa[reg]` (bank `3`), zmiana `0xfca00002u` → `0xfca00003u` odblokuje `sa[9..12]`.
- **Zakres**: `current/payload/mesa/build-mesa.sh` (`sgx_frame530.c`: `sa_secondary()`).
- **Zmiana**:
  1. W `build-mesa.sh` zmienić `0xfca00002u` na `0xfca00003u` w `sa_secondary()`.
- **Weryfikacja**: `bash -n current/payload/mesa/build-mesa.sh`, dry-run na `sgx_frame530.c`; na PD10 `[mesa-gl] verify ... ok=1` i `GPU_UI=1 DIRECT_KMS=1`.
