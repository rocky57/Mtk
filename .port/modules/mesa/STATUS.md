# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-286542ef`, `b427-7b34a23`)**:
  - `pd10-sgx-test --kms-xr24-test` = `KMS_XR24_PRIME_TEST=PASS` (`IMP_HND=1 FB_ID=39`), `blur=21` aktywny.
  - `pd10-mesa-smoke` zgłosiło `CLEAR_RGB=000000` (bo nie żądało `EGL_NATIVE_VISUAL_ID=GBM_FORMAT_XRGB8888`, więc po włączeniu `RGB565` w Mesie wybrało konfig `RGB565` dla bufora `XRGB8888`).
  - `nano-home` logowało `[mesa-gl] export bo=... fd=-1 errno=0`, bo `sgx_pd10_backend.c` nie ustawiało `bo->impl = kb`, przez co `sgxws_bo_valid(bo)` zwracało `false` przed wywołaniem `pd10_bo_export()`.
- **Zmieniono**:
  - `current/payload/mesa/sgx_pd10_backend.c`: ustawiono `bo->impl = kb` w `pd10_bo_alloc()` (suballoc i regular) oraz `pd10_bo_import()`, zerowanie `bo->impl = NULL` w `pd10_bo_free()`, plus log błędów w `pd10_bo_export()`.
  - `current/payload/mesa/pd10-mesa-smoke.c`: dodano `EGL_NATIVE_VISUAL_ID, GBM_FORMAT_XRGB8888` do `win_attr`.
  - `current/payload/home/mesa-gl.h`: dodano log `[mesa-gl] rg16_egl_fail c=%p w=%p err=0x%04x (fallback XR24)`.
  - `current/payload/Dockerfile.mesa` + `current/wrapper.sh.in`: podbito `org.tabletos.pd10.mesa-revision` z `8` na `9`.
- **Oczekiwane na urządzeniu**: `MESA_SMOKE=PASS CLEAR_RGB=00ff40`, `[mesa-gl] export ... fd>=0`, `DIRECT_KMS=1 PRESENT=SGX_DRM_KMS_DIRECT`.
- **Następny krok**: commit → build CI → Full eMMC OTA (zmieniony `sgx_dri.so` i `pd10-mesa-smoke`) → weryfikacja `mesa-probe.txt` i `home.txt` na PD10.
