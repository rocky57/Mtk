# Plan kroku: mesa (boot-2b3d7a12)

- **Hipoteza**: W `boot-2b3d7a12` (`home.txt`) shadery bez Secondary Attributes (`prog_rect`: `rop=1, rbl=1` oraz `f_traw`: `traw=00ff00`) **działają**, natomiast każdy shader czytający SA (`prog_tex`: `tex=000000`, `f_fsu`: `fsu=000000`, `f_fsc`: `fsc=0000ff`, `prog_grad`: `grad=081021`) czyta zera. Powód: `sa_secondary()` w `sgx_frame530.c` (SGX530) koduje `DOUTD` word 1 jako `(cnt - 1) | (reg << 8)` bez bitu 25 (`secondary=1`, `1u << 25`) i bez `kind` w bitach 22–23 (`((cnt - 1) & 3) << 22`), których wymaga SGX535/SGX531 (`sgx_frame.c` linia 945 / `sgx_pds.h`).
- **Zakres**: `current/payload/mesa/build-mesa.sh` (patch na `sgx_frame530.c`: `sa_secondary()`).
- **Zmiana**:
  1. W `build-mesa.sh` dodać patch na `sa_secondary()` w `sgx_frame530.c`: w słowie kontrolnym `DOUTD` (`p[4 * (d + 1) + 1]`) ustawić `(1u << 25) | (((cnt - 1u) & 3u) << 22)` obok `(cnt - 1u) | ((base + 16u * d) << 8)`.
- **Weryfikacja**: `bash -n current/payload/mesa/build-mesa.sh`, `python3 current/payload/home/test-gpu-dl.py`; na PD10 `[mesa-gl] verify fmt=0x36314752 ... ok=1` (`grad=1`, `tex=1`) i `GPU_UI=1 DIRECT_KMS=1`.
