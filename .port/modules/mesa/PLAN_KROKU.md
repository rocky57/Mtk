# Plan kroku: mesa (SGX531, Linux 5.19)

- **Log sprzętowy**: `boot-2ad4eb59` (`b350-7f04139`, `RUNTIME_REVISION=v32.21`)
- **Odkrycie**: `mesa_sig=11 addr=0x4` w **`/lib/pd10-mesa/libgallium-26.2.5.so` + `0x2c3858`** (`0xb5fff858 - 0xb5d3c000`) wewnątrz `eglCreateContext()`, podczas gdy `pd10-mesa-smoke` dalej ma **`MESA_SMOKE=PASS CLEAR_RGB=0000ff`**.
- **Hipoteza**: W `nano-home` (`sgx_compositor()`) przed `mesa_gl_init(W, H)` otwierany jest już `sgx_open_pipe(&p)` na `/dev/dri/renderD128` (drugi klient DRM w tym samym procesie); w `pd10-mesa-smoke` Mesa jest pierwszym i jedynym klientem.
- **Zakres**:
  - `current/payload/home/sgx-present.h` (`sgx_compositor`)
- **Zmiana (1 mały krok)**:
  - Przenieść `int mesa_rc = mesa_gl_init(W, H);` **przed** `sgx_open_pipe(&p)` w `sgx_compositor()` (i dopiero potem otworzyć `sgx_open_pipe(&p)` jako fallback/pomocniczy kanał).
- **Weryfikacja**:
  - Na hoście: `python3 current/payload/home/test-sgx-ui.py`.
  - Na urządzeniu: w `home.txt` brak `mesa_sig=11`, pojawienie się `[sgx_pd10] ctx_init`, `step=ctx_ok`, `step=egl_current_ok` oraz `RENDERER=MESA_GLES2` w `sgx-nano-home.txt`.
