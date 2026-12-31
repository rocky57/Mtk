# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-27e81c13`, `b448-0b59f3c`)**:
  - 4 z 5 testów (`clr=1`, `rop=1`, `rbl=1`, `tex=1`) przeszły na `RGB565`; pozostał tylko `grad=081021(0)`.
- **Zmieniono**:
  - `current/payload/home/mesa-gl.h`: w `mesa_gl_draw_rr_grad()` przekazano `brd_argb ? 1.5f : 0.0f` do `uParams.w`, a w `gfs_src` usunięto `discard` dla `outCol.a < 0.004`.
- **Oczekiwane na urządzeniu**: `[mesa-gl] verify fmt=0x36314752 ... ok=1` w `home.txt` i `GPU_UI=1 DIRECT_KMS=1` w `sgx-nano-home.txt`!
- **Następny krok**: commit → build CI → OTA → weryfikacja `GPU_UI=1` na PD10.
