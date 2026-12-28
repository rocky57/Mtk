# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-5a786ffa`, `b343-bd97dae`)**: **`MESA_SMOKE=PASS` (`PowerVR SGX530`, `OpenGL ES 2.0 Mesa 26.2.5`, `rc=0`, `CLEAR_RGB=0000ff`)**!
- **Zmieniono**:
  - `current/payload/home/mesa-gl.h`: dodano `eglGetError()` oraz logi `step=ctx_enter w=%d h=%d` i `err=0x%x` przy `eglCreateContext()` / `eglCreateWindowSurface()`.
- **Oczekiwane na urządzeniu**: w `home.txt` zobaczyć `step=ctx_enter`, `step=ctx_ok`, `err=0x%x` (lub przejście do `RENDERER=MESA_GLES2`).
- **Następny krok**: build CI/OTA i sprawdzenie `home.txt` oraz `sgx-nano-home.txt`.
