# Status: mesa
- **Etap 4B.1 PASS w CI** (`b285-f24efd7`): Mesa 26.2.5 + `sgx` (`NIR -> USSE`) skompilowana i spakowana na ARMv7.
- **Kolejna blokada (Etap 4B.2)** w `boot-510d8db4/mesa-probe.txt`:
  - `MESA-LOADER: failed to open dri: /usr/lib/gbm/dri_gbm.so: cannot open shared object file` -> `MESA_SMOKE=FAIL REASON=eglInitialize`.
- Plan w `.port/modules/mesa/PLAN_KROKU.md`.
