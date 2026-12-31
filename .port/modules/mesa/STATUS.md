# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-21df297d` / `boot-b8e17e78`, `b432-984f9fd`)**:
  - `home.txt`: `scanout_rgb565_ok 1024x600`, `[mesa-gl] export bo=... fd=7 errno=0 fmt=0x36314752 stride=2048`.
  - `sgx-nano-home.txt` / `sgx-display.txt`: `CPU_UI=0 GPU_UI=1 DIRECT_KMS=1 PRESENT=SGX_DRM_KMS_DIRECT FRAMES=660 FLIPS=720`, ale ekran był **czarny** — brak jakiegokolwiek `[sgx_pd10] rt_init` i `[sgx_pd10] ht_kick` zarówno w `home.txt`, jak i w `mesa-probe.txt` (`CLEAR_RGB=000000`).
  - **Root cause #1 (czarny ekran w `nano-home`):** w `sgx_resource.c:sgx_resource_target()` dla liniowego bufora scanout (`!res->texture`) pozostał warunek `util_format_get_blocksize(res->base.format) != 4 -> return false`, który odrzucał każdy cel `PIPE_FORMAT_B5G6R5_UNORM` (`blocksize=2`). Skutek: `begin_frame()` zawsze zwracało `false`, Mesa nigdy nie wołała `pd10_rt_init` ani `pd10_kick`, a `nano-home` flipowało pusty, wyzerowany bufor RGB565.
  - **Root cause #2 (`CLEAR_RGB=000000` w `pd10-mesa-smoke`):** `eglChooseConfig` ignoruje `EGL_NATIVE_VISUAL_ID`, więc bez pętli po `eglGetConfigAttrib` wybierało 16-bitowy config `RGB565` dla powierzchni `XRGB8888`, `eglCreateWindowSurface` zwracało `EGL_NO_SURFACE`, a smoke test wpadał w gałąź `EGL_NO_SURFACE` i pomijał `glClear`/`glReadPixels`.
- **Zmieniono**:
  - `current/payload/mesa/build-mesa.sh`: dodano patch na `sgx_resource.c:sgx_resource_target()` przepuszczający `PIPE_FORMAT_B5G6R5_UNORM` dla liniowych render targetów / scanout.
  - `current/payload/mesa/pd10-mesa-smoke.c`: wybór `EGLConfig` przez `eglGetConfigAttrib(..., EGL_NATIVE_VISUAL_ID, ...)`, fallback do pbuffer zamiast cichego `NO_SURFACE`, `glFinish()` oraz osobny test `RGB565_OK` / `CLEAR_RGB565`.
  - `current/payload/mesa/sgx_pd10_backend.c`: `fflush(stderr)` po `[sgx_pd10] rt_init` i `ht_kick`.
  - `current/payload/Dockerfile.mesa` + `current/wrapper.sh.in`: podbito `org.tabletos.pd10.mesa-revision` z `9` na `10`.
- **Oczekiwane na urządzeniu**: `MESA_SMOKE=PASS ... CLEAR_RGB=00ff40 RGB565_OK=1 CLEAR_RGB565=00ff40`, w `home.txt` obecne `[sgx_pd10] rt_init` i `[sgx_pd10] ht_kick seq=1 ... rc=0 irq=1`, oraz widoczny obraz UI przy `CPU_UI=0 GPU_UI=1 DIRECT_KMS=1`.
- **Następny krok**: commit → build CI → Full eMMC OTA (zmieniony `sgx_dri.so` i `pd10-mesa-smoke`) → weryfikacja `mesa-probe.txt` i `home.txt` na PD10.
