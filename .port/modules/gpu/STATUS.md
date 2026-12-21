# Modul: gpu
- Etap: Etap 6 (krok 2) — maska 2D trójkąta w `PD10_SGX_PAT_TRIANGLE` zweryfikowana lokalnie w `test-sgx-ui.py`
- Slowa kluczowe logow: mali,gpu,drm,fbdev,egl,mesa,sgx,mmsys2,c2060000,larb3,gdc,bif,irq
- Ostatni dzialajacy punkt: PD10 (`boot-5040bd1f/sgx-probe.txt`): Etap 5b PASS z userspace (`SUBMIT=PASS(128/128) BIF=00008000/00000000 IRQ=1`, `PAGES=5->0`).
- Ostatnia zmiana: zastąpiono liniowy podział bufora w `PD10_SGX_PAT_TRIANGLE` maską 2D trójkąta w `current/payload/module/pd10-sgx-probe.c` i `current/payload/home/test-sgx-ui.py`.
- Oczekiwane na urzadzeniu: na ekranie „GPU SGX531 (TEST)” 4. preset („WZOR”) renderuje wzor `PD10_SGX_PAT_TRIANGLE` przez `DRM_IOCTL_PD10_SGX_SUBMIT` bez bledow `BIF_FAULT` (`BIF=00008000/00000000`, `IRQ=1`).
- Nastepny krok: weryfikacja na PD10 oraz rozbudowa potoku 3D (`VDM/TA -> ISP/TSP -> PBE`) o pelny rasteryzator trojkata.
