# Modul: gpu
- Etap: Etap 5c wdrożony lokalnie (Krok 1 z 2) — ekran „GPU SGX531 (TEST)” w Nano Home (`sgx-ui.h`) renderujący planszę 256×128 RGB565 (512×256 2×) na żywo przez `DRM_IOCTL_PD10_SGX_SUBMIT` bez konfliktu o `/dev/fb0`
- Slowa kluczowe logow: mali,gpu,drm,fbdev,egl,mesa,sgx,mmsys2,c2060000,larb3,gdc,bif,irq
- Ostatni dzialajacy punkt: PD10 (`boot-e60aa9a5/sgx-probe.txt`): **Etap 5b przeszedł 100% czysto z userspace** — `DRM_RENDER_TEST=PASS ... SUBMIT=PASS(128/128) BIF=00008000/00000000 IRQ=1`, `PAGES=5->0`.
- Ostatnia zmiana: dodano `current/payload/home/sgx-ui.h`, podpięto przycisk „GPU SGX531 (TEST)” i obsługę ekranu w `nano-home.c`, dodano `pd10-sgx-uapi.h` do klucza cache `nano-home` w `rebuild.sh` oraz testy `test-sgx-ui.py` w `tools/pd10-quality.py`.
- Oczekiwane na urzadzeniu: w Nano Home „PHOTO / SETTINGS → GPU SGX531 (TEST)” pokazuje kolorową planszę 512×256 wyrenderowaną przez SGX531, status `SGX531 PASS: SUBMIT 128/128` (`BIF=00008000/00000000`) i zapisuje `/run/pd10/sgx-ui.txt`.
- Nastepny krok: **Krok 2 z 2 (Etap 6)** — pełny sprzętowy potok 3D (`VDM/TA -> ISP/TSP -> PBE`) i pierwszy sprzętowy trójkąt 3D na tym ekranie, a następnie wdrożenie nowego UI z makiety.
