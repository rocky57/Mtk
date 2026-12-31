# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-c8ebfd03`, `b447-0c5ee45`)**:
  - `clr`, `rop`, `tex=00ff00(1)`, `traw=00ff00` i `fsu=00ff00` przeszły na `RGB565`; zawiodły tylko `grad` (`discard` dla `r=0`) oraz `rbl` (nieprzezroczysty prostokąt z włączonym `GL_BLEND`).
- **Zmieniono**:
  - `current/payload/home/mesa-gl.h`: w `prog_grad` ograniczono `discard` do `r > 0.0`, a w `mesa_gl_draw_rect()` wyłączono `GL_BLEND` dla nieprzezroczystych prostokątów (`a >= 0.996f`).
- **Oczekiwane na urządzeniu**: `[mesa-gl] verify fmt=0x36314752 ... ok=1` w `home.txt` i `GPU_UI=1 DIRECT_KMS=1` w `sgx-nano-home.txt`!
- **Następny krok**: commit → build CI → OTA → weryfikacja `GPU_UI=1` na PD10.
