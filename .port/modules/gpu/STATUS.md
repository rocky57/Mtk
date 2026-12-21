# Modul: gpu
- Etap: Etap 6 (krok 1) — dodano `PD10_SGX_PAT_TRIANGLE` do UAPI, sterownika `pd10-sgx-probe.c` i `sgx-ui.h` (krok 3 pominiety na prosbe uzytkownika)
- Slowa kluczowe logow: mali,gpu,drm,fbdev,egl,mesa,sgx,mmsys2,c2060000,larb3,gdc,bif,irq
- Ostatni dzialajacy punkt: PD10 (`boot-e60aa9a5/sgx-probe.txt`): Etap 5b PASS z userspace (`SUBMIT=PASS(128/128) BIF=00008000/00000000 IRQ=1`, `PAGES=5->0`).
- Ostatnia zmiana: dodano `PD10_SGX_PAT_TRIANGLE` w `pd10-sgx-uapi.h`, obsluge w `pd10-sgx-probe.c` oraz 4. preset w `sgx_ui_preset_row` (`sgx-ui.h`).
- Oczekiwane na urzadzeniu: na ekranie „GPU SGX531 (TEST)” 4. preset („WZOR”) renderuje wzor `PD10_SGX_PAT_TRIANGLE` przez `DRM_IOCTL_PD10_SGX_SUBMIT` bez bledow `BIF_FAULT` (`BIF=00008000/00000000`, `IRQ=1`).
- Nastepny krok: weryfikacja na PD10 oraz rozbudowa potoku 3D (`VDM/TA -> ISP/TSP -> PBE`) o pelny rasteryzator trojkata.
