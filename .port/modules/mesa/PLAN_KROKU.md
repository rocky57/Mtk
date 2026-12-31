# Plan kroku: mesa (boot-27e81c13)

- **Hipoteza**: 4 z 5 testów (`clr=1`, `rop=1`, `rbl=1`, `tex=1`) już przeszły na `RGB565`! Jedynie `grad=081021(0)` nadal zwraca kolor tła, bo w `prog_grad` (`gfs_src`) drugi `if (outCol.a < 0.004) discard;` (lub gałąź `uParams.w > 0.0` przy `brd_argb == 0`) odrzuca piksele.
- **Zakres**: `current/payload/home/mesa-gl.h` (`gfs_src`, `mesa_gl_draw_rr_grad`).
- **Zmiana**:
  1. W `mesa_gl_draw_rr_grad()` przekazywać `brd_argb ? 1.5f : 0.0f` jako `uParams.w` (zamiast stałego `1.5f`).
  2. W `gfs_src` usunąć `if (outCol.a < 0.004) discard;` (przy `GL_BLEND` przezroczystość obsługuje blender, a `discard` nie jest potrzebny).
- **Weryfikacja**: `python3 current/payload/home/test-gpu-dl.py`; na PD10 `[mesa-gl] verify fmt=0x36314752 ... ok=1` i `GPU_UI=1 DIRECT_KMS=1`!
