# Modul: mesa
- Etap: Wdrożono Etap 4A: `Dockerfile.mesa` + `build-mesa.sh` budują z `apt-get source mesa` bez LLVM ARMv7 `libgbm.so.1`, `libEGL.so.1`, `libGLESv2.so.2`, `libglapi.so.0`, `sgx_dri.so` + `libpd10_sgx_winsys.so` oraz dynamiczny `pd10-mesa-smoke` (eMMC-only `<= 24 MiB`).
- Slowa kluczowe logow: mesa,gbm,egl,gles2,sgx_dri,MESA_SMOKE,SGX_WINSYS_PD10,pd10-ota
- Ostatni dzialajacy punkt: `boot-8c88e1f9` (`b270-f8b8cba`): eMMC `rw`, `load=0.86`, `D_TASKS=0`, jądro Etapu 3 stabilne.
- Ostatnia zmiana: `Dockerfile.mesa`, `mesa/build-mesa.sh`, `mesa/cross-armhf.ini`, `mesa/pd10-mesa-smoke.c`, `wrapper.sh.in`, `rebuild.sh`, `init`, `nanonet/smb-upload.h`, `nanonet/ota-github.h`, `tools/publish-smb-ota.py`, `.github/workflows/build-pd10.yml`.
- Oczekiwane na urzadzeniu: `build-pd10.yml` publikuje paczkę eMMC + Mesa `.so` do GitHub Release `pd10-ota-latest` (działa zwykły przycisk OTA na tablecie), a start eMMC wystawia `mesa-probe.txt` (`SGX_WINSYS_PD10=PASS` + `MESA_SMOKE=PASS`) na SMB.
- Nastepny krok: po potwierdzeniu `mesa-probe.txt` na PD10 — podpięcie backendu Gallium `sgx` (`NIR -> USSE` dla SGX531) bezpośrednio do `sgx_dri.so` (Etap 4B).
