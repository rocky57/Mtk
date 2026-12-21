# Plan 1 kroku: gpu (Etap 6 — minimalny potok 3D VDM/TA -> ISP/TSP -> PBE)
- Hipoteza: Etap 5b/5c potwierdza poprawne działanie BIF, IRQ i zapisu pikseli RGB565 przez SGX531 z userspace (`SUBMIT=PASS(128/128)`), ale do pełnego renderu 3D brakuje jeszcze uruchomienia potoku `VDM/TA -> ISP/TSP -> PBE` (pierwszy sprzętowy trójkąt 3D).
- Zakres: sterownik DRM/SGX (`pd10_sgx` — obsługa `DRM_IOCTL_PD10_SGX_SUBMIT` / rejestry TA/3D), `pd10-sgx-uapi.h` oraz `current/payload/home/sgx-ui.h` (tryb `TRIANGLE` na ekranie „GPU SGX531 (TEST)”).
- Zmiana: dodać minimalny tryb submitu 3D (bufor wierzchołków/VDM + konfiguracja TA/ISP/TSP/PBE dla 1 trójkąta RGB565) oraz opcję `TRIANGLE` w `sgx-ui.h` z pomiarem BIF/IRQ.
- Weryfikacja lokalna: `python3 tools/pd10-quality.py` (testy `test-sgx-ui.py`, `test-sgx-policy.py`, `cc` + `clang`), `git diff --check`.
- Weryfikacja na PD10: na ekranie „GPU SGX531 (TEST)” po wybraniu trybu 3D widać wyrenderowany sprzętowo trójkąt bez błędów `BIF_FAULT` (`BIF=00008000/00000000`, `IRQ=1`).
