# Modul: gpu
- Etap: Etap 6 (krok 1) — `PD10_SGX_PAT_TRIANGLE` zweryfikowany lokalnie w `test-sgx-ui.py` i `pd10-quality.py`
- Slowa kluczowe logow: mali,gpu,drm,fbdev,egl,mesa,sgx,mmsys2,c2060000,larb3,gdc,bif,irq
- Ostatni dzialajacy punkt: PD10 (`boot-5040bd1f/sgx-probe.txt`): Etap 5b PASS z userspace (`SUBMIT=PASS(128/128) BIF=00008000/00000000 IRQ=1`, `PAGES=5->0`).
- Ostatnia zmiana: dodano weryfikacje 4. presetu (`PD10_SGX_PAT_TRIANGLE`) w `current/payload/home/test-sgx-ui.py` i uruchomiono `python3 tools/pd10-quality.py`.
- Oczekiwane na urzadzeniu: na ekranie „GPU SGX531 (TEST)” 4. preset („WZOR”) renderuje wzor `PD10_SGX_PAT_TRIANGLE` przez `DRM_IOCTL_PD10_SGX_SUBMIT` bez bledow `BIF_FAULT` (`BIF=00008000/00000000`, `IRQ=1`).
- Nastepny krok: weryfikacja na PD10 oraz rozbudowa potoku 3D (`VDM/TA -> ISP/TSP -> PBE`) o pelny rasteryzator trojkata.
