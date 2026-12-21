# Plan 1 kroku: gpu (Etap 6a+6b+6c — integracja rejestrów z DDK 3.0.13 i VDM/ISP/TSP/PBE)
- Hipoteza: Pobrano źródła starego kernela 3.0.13 (`/tmp/PD10-SGX531-reference`); `sgx531defs.h` daje flagi `TA_FINISHED` (`0x2000`), `PIXELBE_END_RENDER` (`0x40000`), `TRIG_TA`/`TRIG_3D` i `BIF_TA/3D_REQ_BASE`, ale nie definiuje rejestrów VDM/ISP/TSP/PBE (te są w uKernelu `drivers/system_vendor_lib/libsrv_init.so` / `libGLESv2_mtk.so` lub `The1TrueJoe/powervr_sgx`).
- Zakres: `/tmp/PD10-SGX531-reference/services4/srvkm/hwdefs/sgx531defs.h`, `current/payload/module/pd10-sgx-policy.h`, `current/payload/module/pd10-sgx-probe.c`.
- Zmiana: dodać definicje `TA_FINISHED`, `PIXELBE_END_RENDER`, `TRIG_TA`/`TRIG_3D`, `BIF_TA/3D_REQ_BASE` z `sgx531defs.h` oraz rozstrzygnąć źródło bloków VDM/ISP/TSP/PBE (ekstrakcja z `libsrv_init.so`+`libGLESv2_mtk.so` vs `The1TrueJoe/powervr_sgx` z `docs/GPU-BRINGUP-PLAN.md`).
- Weryfikacja: `python3 current/payload/module/test-sgx-policy.py` i `git diff --check`.
