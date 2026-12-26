# Status: mesa
- **Etap 4B.2 PASS na sprzęcie** (`boot-0d3d8a09`, `b286-e2ab59b`): `dri_gbm.so` ładuje się poprawnie.
- **Kolejna blokada (Etap 4B.3)**: `DRI2: failed to create screen` (`MESA_SMOKE=FAIL REASON=eglInitialize`), bo `sgx_powervr_sgx.c` wywołuje ioctle `powervr_sgx_drm.h` zamiast `pd10-sgx-uapi.h`.
- Plan w `.port/modules/mesa/PLAN_KROKU.md`.
