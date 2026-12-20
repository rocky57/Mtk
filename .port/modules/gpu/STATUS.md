# Modul: gpu
- Etap: Etap 4a+4b (fix AXI hang) — usunięto odczyt zegarowo zablokowanych rejestrów `0x0D00`/`0x0A0C` przy `CLKGATECTL=0` + dodano znaczniki `note` w `init` wokół `drm`/`pd10-sgx-probe`/`pd10-sgx-test` (przed testem CI + PD10)
- Slowa kluczowe logow: mali,gpu,drm,fbdev,egl,mesa,sgx,mmsys2,c2060000,larb3,gdc,bif,irq
- Ostatni dzialajacy punkt: Etap 3b ZALICZONY na fizycznym PD10 (`boot-16dd9c2c`: `STAGE3B_RAN=1`, `BIF_2LVL_OK=1`, `EVT_EN=00004000`, `EVT_EN_OK=1`, `IRQ_SPURIOUS=0`, `POST_RST_IDLE=1/00000001`).
- Ostatnia zmiana: w `pd10-sgx-probe.c` usunięto nowe odczyty `readl(0x0D00)` i `readl(0x0A0C)` (blok USE jest wygaszony przy `CLKGATECTL=0` i wiesza szynę AXI przy `T≈8.4s`), zachowując pełny DRM render-node `/dev/dri/renderD128` i `pd10-sgx-test`; w `init` dodano znaczniki `note` (`stages.txt`/`/dev/pmsg0`) przed/po każdym podetapie Stage 4b.
- Oczekiwane na urzadzeniu: brak zawieszenia po kalibracji, nowy katalog `boot-*` na SD (i przez USB `PD10-USB-capture.sh`) z `DRM_MODULE=LOADED`, `STAGE4B_DRM=1 DRM_MINOR=128`, `DRM_RENDER_TEST=PASS ... PAGES=5->0`.
- Nastepny krok: po zaliczeniu 4a+4b na PD10 przejść do Etapu 4c — załadowanie otwartego mikrokodu USSE dla SGX531 (`The1TrueJoe/powervr_sgx`) i odebranie pierwszego realnego przerwania `IRQ=31` (`SW_EVENT`).
