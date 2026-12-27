# PLAN KROKU: mesa (Stage 4B.3 — diagnoza błędu w sgxws_ctx_create)

## Obserwacja (`boot-0a30296a/mesa-probe.txt`, `b302-b02734b`)
- `eglInitialize()` przeszło (`PLATFORM=gbm EGL=1.5`).
- `Segmentation fault` ustąpiło.
- `pd10-mesa-smoke` odpada na `sgx: context creation failed` (`REASON=context-or-surface ncfg=0 err=0x3000`) zaraz po `[sgx_pd10] ctx_init ctx=0x4c4500`.

## Plan 1 małego kroku
1. W `current/payload/mesa/sgx_pd10_backend.c` dodać logowanie błędów (`rc != 0`) w `pd10_bo_alloc` (`BO_CREATE`, `BO_MMAP`, `mmap`), żeby w jednym boocie zobaczyć dokładną przyczynę `sgx: context creation failed`.
