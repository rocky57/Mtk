# Status: mesa
- Etap 4A (`boot-ea29cb49`, `b274-81e05a9`):
  - `SGX_WINSYS_PD10=PASS CORE=0x01160000 REV=0x00010100 VA_BITS=28 BO_VA=0x00400000 MMAP=1` — **PASS**.
  - `MESA_LOADER_DRIVER_OVERRIDE=kms_swrast` usunął błąd `undefined symbol: __driDriverExtensions` (`EGL=1.4`).
- Kolejna blokada: `MESA_SMOKE=FAIL REASON=context-or-surface PLATFORM=gbm EGL=1.4` (GBM nie wspiera `EGL_PBUFFER_BIT` w `eglChooseConfig`).
- Plan w `.port/modules/mesa/PLAN_KROKU.md`.
