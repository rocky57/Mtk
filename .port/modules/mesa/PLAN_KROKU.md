# Plan kroku: mesa (boot-3c013102)

- **Hipoteza**: `pd10-mesa-smoke` (`glClear`) przechodzi 100% na `XR24` i `RGB565` (`00ff40`/`00ff42`), natomiast w `nano-home` `mesa_gl_begin_frame()` włącza `GL_BLEND` przed `rect`/`grad`/`bg`, co w `sgx_draw530.c:745` wymusza skompilowany epilog USSE + SA data zamiast fixed `iter_shader` — stąd `rect=21175b`, `grad=0a1122` (`discard` przy zerowych uniformach SA) i `bg=000000`.
- **Zakres**: `current/payload/home/mesa-gl.h` (`mesa_gl_verify_rendering`).
- **Macierz diagnostyczna (1 boot, 5 niezależnych pól 64×64 na czystym tle `0a1122`)**:
  1. `clr` — `glClear(0x0a1122)` (baza kontrolna `BGOBJ`).
  2. `rect_op` — `glDisable(GL_BLEND)` + `mesa_gl_draw_rect(0,0,64,64, 0xffe82020)` (test fixed `iter_shader`, bez SA/blendu).
  3. `rect_bl` — `glEnable(GL_BLEND)` + `mesa_gl_draw_rect(64,0,64,64, 0xffe82020)` (test skompilowanego epilogu `GL_BLEND` + SA).
  4. `grad_op` — `glDisable(GL_BLEND)` + `mesa_gl_draw_rr_grad(128,0,64,64, 0, 0xff1860e8, 0xff1860e8, 0)` (test skompilowanego FS + SA bez blendu).
  5. `tex_op` — `glDisable(GL_BLEND)` + tekstura 2×2 `0xff00ff00` na `(192,0,64,64)` (test ścieżki tekstur).
  + wypisać `loc_rect/loc_color/loc_grad_top/loc_tex_tint` oraz `glGetError()` w linii `[mesa-gl] verify ...`.
- **Weryfikacja**: `python3 current/payload/home/test-gpu-dl.py`; na PD10 tabela 5 pól w `home.txt` jednoznacznie wskaże, czy winny jest epilog `GL_BLEND`, skompilowany USSE/SA, czy `ht_tri`. Fallback `CPU_UI` chroni ekran przed zielonym artefaktem.
