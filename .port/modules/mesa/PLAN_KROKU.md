# Plan kroku: mesa (boot-c8ebfd03)

- **Hipoteza**: Ogromny przełom: `clr`, `rop`, `tex=00ff00(1)`, `traw=00ff00` oraz `fsu=00ff00` (skompilowany FS + `sa_secondary`!) już przeszły na `RGB565`! Zawodzą już tylko 2 rzeczy:
  1. `grad=081021(0)` — w `mesa-gl.h` `prog_grad` przy `radius = 0` ma `if (d2 > r * r) discard;` (gdzie `d2 > 0` przez zaokrąglenie `halfSz` odrzuca piksele, gdy `r == 0`).
  2. `rbl=181442(0)` — `GL_BLEND` ON w `prog=0` (skompilowany epilog blendu w `sgx_draw530.c` / `sgx_program.c` czyta bufor PBE jako źródło `o0`, co na `RGB565`/SGX531 wymaga poprawnego `sa` lub `prog_rect` bez `GL_BLEND` dla nieprzezroczystych prostokątów).
- **Zakres**: `current/payload/home/mesa-gl.h` (`prog_grad`, `mesa_gl_draw_rect`, `mesa_gl_verify_rendering`).
- **Zmiana**:
  1. W `prog_grad`: przy `uParams.z <= 0.0` (brak zaokrąglenia) nie wykonywać `discard` na narożnikach.
  2. W `mesa_gl_draw_rect()`: gdy `a >= 0.996f` (nieprzezroczysty prostokąt, jak `rbl` i większość kafli UI), tymczasowo wyłączać `GL_BLEND` (używa szybkiego `iter_shader` zamiast epilogu blendu), a w `mesa_gl_verify_rendering()` przetestować `rbl` z półprzezroczystym kolorem `0x80e82020U` i sprawdzić czy `RGB565` przechodzi `ok=1`.
- **Weryfikacja**: `python3 current/payload/home/test-gpu-dl.py`; na PD10 `[mesa-gl] verify fmt=0x36314752 ... ok=1` i `GPU_UI=1 DIRECT_KMS=1`!
