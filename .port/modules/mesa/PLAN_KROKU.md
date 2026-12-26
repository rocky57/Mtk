# PLAN KROKU: mesa (Stage 4B.3 — wymuszenie sterownika sgx dla pd10-sgx)

## Obserwacja (`boot-6a9fbb5e/mesa-probe.txt`, `b293-701201d`)
- `LIBGL_DEBUG=verbose` i `EGL_LOG_LEVEL=debug` są aktywne, ale brak jakiegokolwiek wpisu `[sgx_pd10] open ...`.
- `pd10-sgx-probe.c:2671` rejestruje `drm_driver.name = "pd10-sgx"`.
- Mesa `loader` / `dri2` nie mapuje nazwy `"pd10-sgx"` na sterownik Gallium `"sgx"`, więc `dri2_create_screen` odpada przed wywołaniem `sgxws_powervr_sgx_dev_create()`.

## Plan 1 małego kroku
1. W `current/payload/init` przy uruchomieniu `pd10-mesa-smoke` dodać `MESA_LOADER_DRIVER_OVERRIDE=sgx` (bez zmiany innych plików).
