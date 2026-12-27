# Status: mesa

- **Etap 4A PASS na sprzęcie** (`boot-3e28d056`, `b277-273e954`): `SGX_WINSYS_PD10=PASS CORE=0x01160000 REV=0x00010100 VA_BITS=28 BO_VA=0x00b23000 MMAP=1`.
- **Etap 4B.1 & 4B.2 PASS na sprzęcie** (`boot-0d3d8a09`, `b286-e2ab59b`): Mesa 26.2.5 (`sgx` `NIR->USSE`) cross-kompiluje się na ARMv7, `dri_gbm.so` i `libgallium-26.2.5.so` ładują się poprawnie.
- **Etap 4B.3 PASS (`MESA_SMOKE=PASS`) na sprzęcie** (`boot-f4ce58a5`, `b304-d0695dd`):
  - `MESA_SMOKE=PASS PLATFORM=gbm EGL=1.5 VENDOR="Mesa" RENDERER="PowerVR SGX545 (ISP counters)" VERSION="OpenGL ES 3.0 Mesa 26.2.5"`.
  - Pozostało dopięcie `rt_handle` w `pd10_kick()` (`DRM_IOCTL_PD10_SGX_SUBMIT_JOB` zwraca `-22` przy `rt_handle=0`).
- Plan bieżącego kroku w `.port/modules/mesa/PLAN_KROKU.md`.
