# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-3c013102`, `b438-4224730`)**:
  - `mesa-probe.txt`: **PEŁNY PASS** (`MESA_SMOKE=PASS ... CLEAR_RGB=00ff40 RGB565_OK=1 CLEAR_RGB565=00ff42`).
  - `home.txt`: `clr=081021(1)` / `0a1122(1)` PASS, ale `rect=21175b(0)`, `grad=0a1122(0)`, `bg=000000(1)` z włączonym `GL_BLEND` → bezpieczny fallback na `CPU_UI=1` (`DRM_KMS_ZERO_COPY`).
- **Zmieniono**:
  - `current/payload/home/mesa-gl.h`: dodano `glGetError` i rozbudowano `mesa_gl_verify_rendering()` o 5-punktową macierz niezależnych pól (`clr`, `rop` bez `GL_BLEND`, `rbl` z `GL_BLEND`, `grad` bez `GL_BLEND`, `tex` bez `GL_BLEND`) + log `err=0x... locs=...`.
- **Oczekiwane na urządzeniu**: linia `[mesa-gl] verify fmt=... clr=... rop=... rbl=... grad=... tex=... err=... locs=... ok=...` w `home.txt`, jednoznacznie izolująca epilog `GL_BLEND` vs skompilowany USSE/SA vs `ht_tri`.
- **Następny krok**: commit → build CI → OTA → odczyt 5-punktowej macierzy w `home.txt` i docelowy fix w `mesa-gl.h` / `sgx_dri.so`.
