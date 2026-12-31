# Plan kroku: drm_kms (KMS-7e: bo->impl w sgx_pd10_backend.c -> PRIME export + DIRECT_KMS=1)

- Hipoteza (`boot-286542ef`, `b427-7b34a23`):
  1. Kernel `drm_kms` + PRIME + MDP HW działa w 100%: `vcodec-probe.txt` zwraca `KMS_XR24_PRIME_TEST=PASS BO_VA=0x008c4000 DMA=0x0c400000 IMP_HND=1 FB_ID=39`.
  2. `home.txt` pokazuje `[mesa-gl] export bo=0x148f200 fd=-1 errno=0 fmt=0x34325258 stride=4096`: ioctl `PRIME_HANDLE_TO_FD` w ogóle nie został wywołany, bo `sgx_resource.c:387` sprawdza `sgxws_bo_valid(&res->bo)` (`bo->impl != NULL`), a `sgx_pd10_backend.c` nigdy nie ustawia `bo->impl = kb`.
- Zakres: `current/payload/mesa/sgx_pd10_backend.c`, `current/payload/home/mesa-gl.h`, `current/payload/mesa/pd10-mesa-smoke.c`, `current/payload/Dockerfile.mesa`, `current/wrapper.sh.in`.
- Zmiana (1 krok):
  1. W `sgx_pd10_backend.c`: ustawić `bo->impl = kb;` w `pd10_bo_alloc()` (oba warianty: suballoc i zwykły) oraz w `pd10_bo_import()`, a w `pd10_bo_free()` zerować `bo->impl = NULL;` oraz dodać jednorazowy log błędu w `pd10_bo_export()`.
  2. W `mesa-gl.h`: w nieudanej gałęzi `RGB565` zalogować `eglGetError()` + `c565`/`w565` i czysto zwolnić zasoby przed fallbackiem na `XR24`.
  3. W `pd10-mesa-smoke.c`: dodać `EGL_NATIVE_VISUAL_ID, GBM_FORMAT_XRGB8888` do `win_attr` (usuwa fałszywy mismatch `RGB565` config vs `XR24` gbm surface i przywraca `CLEAR_RGB=00ff40`).
  4. Podbicie `mesa-revision` w `Dockerfile.mesa` i `wrapper.sh.in` (8 -> 9) dla przebudowy `sgx_dri.so` z poprawionym `sgx_pd10_backend.c`.
- Weryfikacja: host `test-mesa-build-policy.py`, `test-sgx-winsys.py`, `test-gpu-dl.py`; na PD10: `MESA_SMOKE=PASS CLEAR_RGB=00ff40`, `[mesa-gl] export ... fd>=0`, `DIRECT_KMS=1 CPU_UI=0 GPU_UI=1 PRESENT=SGX_DRM_KMS_DIRECT`.
