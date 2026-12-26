# Status: mesa
- **Etap 4A PASS na sprzęcie** (`boot-3e28d056`, `b277-273e954`):
  - `SGX_WINSYS_PD10=PASS CORE=0x01160000 REV=0x00010100 VA_BITS=28 BO_VA=0x00b23000 MMAP=1`
  - `MESA_SMOKE=PASS PLATFORM=gbm EGL=1.4 VENDOR="Mesa/X.org" RENDERER="softpipe" VERSION="OpenGL ES 3.1 Mesa 22.3.6"`
- Następny etap: **Etap 4B** — integracja Gallium drivera `sgx` (`The1TrueJoe/powervr_sgx`, `NIR -> USSE`) z `sgx_winsys_pd10` i `pd10-sgx-probe.ko`, aby `RENDERER` przeszedł z `softpipe` na sprzętowy `SGX 531`.
- Plan w `.port/modules/mesa/PLAN_KROKU.md`.
