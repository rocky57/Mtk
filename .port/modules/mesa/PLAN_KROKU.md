# Plan kroku: mesa (boot-4aa1a940)

- **Hipoteza**: W `boot-4aa1a940` (`b459-14899ea`) wszystkie 4 kwadraty `sa=00ff00/00ff00/00ff00/00ff00` pobiegły z `sa_mode=0`, bo znacznik włożyliśmy do `uCol.a`, a na celach bez kanału alfa (`RG16` i `XR24` przy wyłączonym `GL_BLEND`) NIR wyciął `uCol.a` jako martwy kod.
- **Zakres**: `current/payload/home/mesa-gl.h` (`mesa_gl_verify`), `current/payload/mesa/build-mesa.sh` (`sgx_frame530.c`).
- **Zmiana**:
  1. W `mesa-gl.h` przenieść znaczniki macierzy z `uCol.a` do żywego kanału **`uCol.r`** (`0.125f=0x3e000000`, `0.25f=0x3e800000`, `0.5f=0x3f000000`, `0.75f=0x3f400000`, z `uCol.g=0.4f`, `uCol.b=0.9f`, `uCol.a=1.0f`).
  2. W `build-mesa.sh` (`sgx_frame530.c`) dopasować sentinele (`0x3e800000 -> 1`, `0x3f000000 -> 2`, `0x3f400000 -> 3`) i zalogować po 1 linii `[sgx_ht_sa] mode=%d pds0=%08x pds1=%08x sa0..3=...` na każdy tryb, żeby mieć 100% dowód wykonania każdego wariantu.
- **Weryfikacja**: `bash -n current/payload/mesa/build-mesa.sh`, dry-run na `sgx_frame530.c`, `python3 current/payload/home/test-gpu-dl.py`; na PD10 w `home.txt` log `[sgx_ht_sa] mode=1..3` i wynik `sa=...`.
