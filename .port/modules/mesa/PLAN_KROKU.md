# Plan kroku: mesa (boot-73111549)

- **Hipoteza**: W `boot-73111549` (`b461-dc7333e`) wszystkie 4 tryby `DOUTD` (`sa0..sa3`, potwierdzone logiem `[sgx_ht_sa] mode=1..3`) dały identyczne `00ff00`, podczas gdy `fsc` zawsze daje `ff00ff`, a `fuv` (`0 SA`) jest idealne (`817e00`). Dowodzi to, że `sa[9..12]` nigdy nie są zapisywane przez `DOUTD` w `sa_secondary()`, natomiast `limm` (używany w `clr`/`rop`) i `DOUTU` (secondary `pa[k]` == main `sa[k]`) działają na SGX531 w 100%.
- **Zakres**: `current/payload/mesa/build-mesa.sh` (`sgx_frame530.c`: `sa_secondary()`), `current/payload/home/mesa-gl.h` (posprzątanie tymczasowej macierzy `sa0..sa3`).
- **Zmiana**:
  1. W `build-mesa.sh` zastąpić w `sgx_frame530.c` `DOUTD` w `sa_secondary()` krótkim secondary shaderem USSE **`limm pa[base+i], #sa[i]`** (`lo = (v & 0x1fffff) | (reg << 21)`, `hi = 0xfca00002 | (last ? 0x40000 : 0) | ((v>>21 & 0x1f)<<4) | ((v>>26)<<12)`), uruchamianym przez 1-wierszowy PDS `DOUTU_DS0 + HALT` i zwalnianym przez `sgxws_code_free()`.
  2. W `mesa-gl.h` usunąć tymczasową macierz `p_sa[4]` z `mesa_gl_verify_rendering()` (zostawić `fsc`, `fsu`, `fuv`).
- **Weryfikacja**: `bash -n current/payload/mesa/build-mesa.sh`, dry-run na `sgx_frame530.c`, `python3 current/payload/home/test-gpu-dl.py`; na PD10 `[mesa-gl] verify fmt=0x36314752 ... grad=...(1) tex=...(1) ... ok=1` i `GPU_UI=1 DIRECT_KMS=1`.
