# Modul: gpu
- Etap: Etap 6a (przygotowanie) — definicje `TA_FINISHED`/`PIXELBE_END_RENDER`/`TRIG_TA`/`TRIG_3D`/`BIF_TA_3D_REQ_BASE` z `sgx531defs.h` w `pd10-sgx-policy.h`
- Slowa kluczowe logow: mali,gpu,drm,fbdev,egl,mesa,sgx,mmsys2,c2060000,larb3,gdc,bif,irq
- Ostatni dzialajacy punkt: PD10 (`boot-5040bd1f/sgx-probe.txt`): Etap 5b PASS z userspace (`SUBMIT=PASS(128/128) BIF=00008000/00000000 IRQ=1`, `PAGES=5->0`).
- Ostatnia zmiana: dodano stałe zdarzeń TA/3D/PBE i rejestrów `BIF_TA/3D/ZLS_REQ_BASE` z `sgx531defs.h` (DDK 3.0.13) do `pd10-sgx-policy.h`, `pd10-sgx-probe.c` i `test-sgx-policy.py`.
- Oczekiwane na urzadzeniu: gotowe stałe pod obsługę przerwań `TA_FINISHED` + `PIXELBE_END_RENDER` i mapowanie kolejek BIF TA/3D.
- Nastepny krok: pozyskanie układu bloków/stanu `VDM/ISP/TSP/PBE` z `The1TrueJoe/powervr_sgx` (lub `libsrv_init.so`/`libGLESv2_mtk.so`) i realizacja Etapu 6a (`VDM/TA kick`).
