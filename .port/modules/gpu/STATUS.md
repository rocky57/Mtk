# Modul: gpu
- Etap: Etap 6a+6b (przygotowanie) — rejestry TA/3D/ISP/PBE i obsługa IRQ `TA_FINISHED`/`PIXELBE_END_RENDER` w `pd10-sgx-probe.c`
- Slowa kluczowe logow: mali,gpu,drm,fbdev,egl,mesa,sgx,mmsys2,c2060000,larb3,gdc,bif,irq
- Ostatni dzialajacy punkt: PD10 (`boot-8e827cd2/sgx-probe.txt`): Etap 5b PASS z userspace (`SUBMIT=PASS(128/128) BIF=00008000/00000000 IRQ=1`, `PAGES=5->0`).
- Ostatnia zmiana: dodano stałe rejestrów TA/3D/ISP/PBE (`0x0200..0x0ad4`) z `powervr_sgx` i rozszerzono `pd10_sgx_probe_isr` o `TA_FINISHED` + `PIXELBE_END_RENDER` (`test-sgx-policy.py` PASS).
- Oczekiwane na urzadzeniu: brak regresji Stage-5b oraz gotowy ISR pod przerwania `TA_FINISHED` i `PIXELBE_END_RENDER`.
- Nastepny krok: realizacja Etapu 6b (host-tiled Parameter Buffer + PBE `emitpix1` + `3D_KICK` `0x0428`) i Etapu 6a (`TA_KICK` `0x0200`).
