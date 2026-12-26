# Modul: mesa
- Etap: Etapy 1–3 gotowe; tablet działa na `eMMC SYSTEM` (`rw`, `boot-74ff4db9` `v32.21`). Brakuje Etapu 4A: pobrania źródeł Mesy + `The1TrueJoe/powervr_sgx` (`mesa/` `NIR -> USSE`) w `Dockerfile.mesa`, wpięcia `sgx_winsys_pd10`, spakowania `pd10-mesa-smoke` (`mesa-probe.txt`) i publikacji eMMC OTA do GitHub Release `pd10-ota-latest`.
- Slowa kluczowe logow: mesa,gbm,egl,gles2,sgx_dri,nir,usse,pd10-mesa-smoke,pd10-ota
- Ostatni dzialajacy punkt: `boot-74ff4db9`: jądro Etapu 3 (`wait_event_timeout` IRQ, `PD10_CAP_MESA_WINSYS`) stabilne na eMMC `rw`.
- Ostatnia zmiana: `current/payload/mesa/*` (`cross-armhf.ini`, `build-mesa.sh`, `sgx_winsys_pd10.c/.h`, `pd10-mesa-smoke.c`), `Dockerfile.mesa`.
- Oczekiwane na urzadzeniu: przycisk GitHub OTA na eMMC pobiera paczkę z `pd10-ota-latest` (w tym `.so` Mesy), a `pd10-mesa-smoke` zapisuje `mesa-probe.txt` na SMB.
- Nastepny krok: `/port-patch mesa` (Etap 4A).
