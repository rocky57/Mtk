# Status: mesa
- Etap 4A (`boot-c752914b`, `b273-246ad87`): `SGX_WINSYS_PD10=PASS CORE=0x01160000 REV=0x00010100 VA_BITS=28 BO_VA=0x00b23000 MMAP=1` — **PASS na sprzęcie**.
- Kolejna blokada (Etap 4B): `MESA-LOADER: driver exports no extensions (/run/pd10/mesa-dri/pd10-sgx_dri.so: undefined symbol: __driDriverExtensions)` -> `MESA_SMOKE=FAIL REASON=context-or-surface`.
- Plan w `.port/modules/mesa/PLAN_KROKU.md`.
