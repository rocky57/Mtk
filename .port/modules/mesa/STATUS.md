# Status: mesa

- **Etap 4A PASS na sprzęcie** (`boot-3e28d056`, `b277-273e954`): `SGX_WINSYS_PD10=PASS CORE=0x01160000 REV=0x00010100 VA_BITS=28 BO_VA=0x00b23000 MMAP=1`.
- **Etap 4B.1 & 4B.2 PASS na sprzęcie** (`boot-0d3d8a09`, `b286-e2ab59b`): Mesa 26.2.5 (`sgx` `NIR->USSE`) cross-kompiluje się na ARMv7, `dri_gbm.so` i `libgallium-26.2.5.so` ładują się poprawnie.
- **Etap 4B.3 (w trakcie)**:
  - `current/payload/mesa/sgx_pd10_backend.c` zaimplementowany nad `pd10-sgx-uapi.h` (`GET_PARAM`, `BO_CREATE`, `BO_MMAP`, `SUBMIT_JOB`).
  - `MESA_LOADER_DRIVER_OVERRIDE=sgx` w `current/payload/init` wymusza ładowanie `sgx` dla `pd10-sgx`.
  - W `boot-c30d4660` (`b298-fe8c929`) backend został wywołany (`[sgx_pd10] open fd=5 get_param rc=0 core=0x01160000 rev=0x00010100`), ale przedwczesny `return` w patchu `sgx_frame.c` ominął inicjalizację `d->core` (`SIGSEGV`).
  - W `current/payload/mesa/build-mesa.sh` poprawiono patch `sgx_frame.c` (`goto pd10_dev_ok;` + `re.DOTALL` + `sys.exit(1)` przy braku dopasowania) — czeka na weryfikację w kolejnym boocie.
- Plan bieżącego kroku w `.port/modules/mesa/PLAN_KROKU.md`.
