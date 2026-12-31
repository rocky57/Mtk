# Modul: drm_kms
- Etap: wdrożono krok `KMS-7` — sprzętowy scanout `SGX531 XR24 → PRIME DMA-BUF → DRM KMS → MDP HW (0% CPU) → DPI RGB565` odblokowujący `CPU_UI=0 GPU_UI=1 DIRECT_KMS=1` w `nano-home`.
- Slowa kluczowe logow: drm,kms,pd10-mt6575-display,fb0,lcd,dpi,vsync,vblank,flip,page_flip,card0,sgx,GPU_UI,CPU_UI,DIRECT_KMS,scanout_ok,M19_MDP_XR24_RED
- Ostatni dzialajacy punkt: `boot-48272246` (`b411-0583700`): 6/6 shaderów i 3 atlasy czcionek działały na SGX531 (`FRAMES=210`, `GPU_US=28663`, 0 błędów BIF), ale `scanout565=0` (`fmt=XR24`) blokował `gpu_ui_ready=1`.
- Ostatnia zmiana: `mesa-gl.h`/`sgx-present.h`/`kms-present.h` eksportują PRIME dla `XR24` i odblokowują `gpu_ui_ready=1`; `pd10-sgx-probe.c` dodaje `DRM_FORMAT_XRGB8888` + 2 bufory scanout RGB565 konwertowane sprzętowo przez `pd10_mdp_blit_phys()`; `init` ładuje `pd10-vcodec-drv` przed `sgx-ready`.
- Oczekiwane na urzadzeniu: `sgx-nano-home.txt` i `sgx-stage9.txt` pokazują `CPU_UI=0 GPU_UI=1 DL_CMDS>0 DL_DROP=0 DIRECT_KMS=1 PRESENT=SGX_DRM_KMS_DIRECT`, poprawny obraz UI i kolory R/B na ekranie PD10.
- Nastepny krok: zweryfikować `CPU_UI=0 GPU_UI=1` i kolory na żywym PD10, a w razie drobnych różnic wizualnych w shaderach skorygować sam GLSL.
