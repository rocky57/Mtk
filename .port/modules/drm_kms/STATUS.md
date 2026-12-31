# Modul: drm_kms
- Etap: wdrożono krok `KMS-7c` — obsługa `ARGB8888` (`AR24`) obok `XRGB8888` (`XR24`), preferencja `EGL_NATIVE_VISUAL_ID=XRGB8888`, brak podwójnego `eglSwapBuffers`, logowanie eksportu PRIME, test kernela `--kms-xr24-test` oraz drag górnej belki ~60 FPS (`16 ms`).
- Slowa kluczowe logow: drm,kms,pd10-mt6575-display,fb0,lcd,dpi,vsync,vblank,flip,page_flip,card0,sgx,GPU_UI,CPU_UI,DIRECT_KMS,scanout_ok,XR24_BUF,KMS_XR24_PRIME_TEST
- Ostatni dzialajacy punkt: `boot-57048465` / `boot-2c389cd9` (`b416-148fc79`): `STAGE6..8=PASS`, `XR24_BUF=2`, `FAZA2_RECOVER=PASS`, `M19_MDP_XR24_RED OK=1`, SGX531 wyrenderował `540` klatek `1024x600` w ~29 ms/klatkę (`bif=00008000/00000000`), ale `mesa_gl_swap_export_dmabuf()` odpadło na 1. klatce (`DIRECT_KMS=0`).
- Ostatnia zmiana: `mesa-gl.h`/`sgx-present.h`/`kms-present.h`/`pd10-sgx-probe.c` akceptują `ARGB8888`+`XRGB8888` i logują `export bo/fd/errno/fmt/stride`; usunięto podwójne `mesa_gl_end_frame()`; dodano `--kms-xr24-test` w `pd10-sgx-test.c` + `init`; `nano-home.c` obniżyło `drag_next_ms` z `50` na `16 ms`.
- Oczekiwane na urzadzeniu: `KMS_XR24_PRIME_TEST=PASS`, `[mesa-gl] export ... fd>=0`, `CPU_UI=0 GPU_UI=1 DIRECT_KMS=1 PRESENT=SGX_DRM_KMS_DIRECT` i płynna górna belka na ekranie PD10.
- Nastepny krok: po potwierdzeniu `DIRECT_KMS=1` na fizycznym PD10 przejść do `pd10-video` (YouTube + MDP HW `I420 -> RGB565`).
