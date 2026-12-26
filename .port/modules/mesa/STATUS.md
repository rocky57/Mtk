# Modul: mesa
- Etap: `boot-5645b63c` (`b270-a24cc07`) potwierdził załadowanie `libgbm.so.1`, `libEGL.so.1`, `libGLESv2.so.2` (`EGL=1.4`, `drm_fd=3`) na eMMC; brakowało aliasu `pd10-sgx_dri.so` oraz zgodnych nazw symboli `pd10_ws_*` w `pd10-mesa-smoke.c`.
- Slowa kluczowe logow: mesa,gbm,egl,gles2,sgx_dri,pd10-sgx_dri,MESA_SMOKE,SGX_WINSYS_PD10
- Ostatni dzialajacy punkt: `boot-5645b63c`: `FAZA6_CUBE_1024x600=PASS`, `MESA_LIBS gbm=1 egl=1 gles2=1 drm_fd=3`.
- Ostatnia zmiana: `current/payload/init` (alias `pd10-sgx_dri.so`), `current/payload/mesa/pd10-mesa-smoke.c` (symbole `pd10_ws_init_fd`/`pd10_ws_bo_*`).
- Oczekiwane na urzadzeniu: `SGX_WINSYS_PD10=PASS` (`CORE=0x01160000`, `MMAP=1`) oraz `MESA_SMOKE=PASS` w `mesa-probe.txt`.
- Nastepny krok: build CI + weryfikacja `mesa-probe.txt` na PD10, następnie Etap 4B (`NIR -> USSE`).
