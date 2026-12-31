# Modul: drm_kms
- Etap: wdrożono krok `KMS-7b` — naprawiono regresję `MFG_IDLE stuck 0` (`clkstat=00000008`, `-EAGAIN`) po `SOFT_RESET` i dodano diagnostykę ścieżki `XR24 -> MDP -> DPI`.
- Slowa kluczowe logow: drm,kms,pd10-mt6575-display,fb0,lcd,dpi,vsync,vblank,flip,page_flip,card0,sgx,GPU_UI,CPU_UI,DIRECT_KMS,scanout_ok,XR24_BUF,MFG_IDLE
- Ostatni dzialajacy punkt: `boot-48272246` (`b411-0583700`): `STAGE6..8=PASS`, 6/6 shaderów + 3 atlasy czcionek na SGX531 (`FRAMES=210`, 0 błędów BIF); w `boot-0880d80a` (`b415-13919ee`) `mesa-gl.h` potwierdził `fmt=XR24 scanout_ok=1`, ale `CLKGATECTL_AUTO` po `SOFT_RESET` blokował `MFG_IDLE=0`.
- Ostatnia zmiana: w `pd10-sgx-probe.c` zerowanie `CLKGATECTL`/`CLKGATECTL2` (`0U`) po `SOFT_RESET` (`wait_mfg_idle`, `reset_gpu:`, `ta_submit`, `recover`), pole `XR24_BUF=%u` i logi błędów `XR24`/`MDP` w `pd10-sgx-probe.c` oraz `kms-present.h` + strażnik w `test-sgx-policy.py`.
- Oczekiwane na urzadzeniu: `STAGE6..8=PASS`, `XR24_BUF=2`, brak `MFG_IDLE stuck 0`, a w `sgx-nano-home.txt`/`sgx-stage9.txt` `CPU_UI=0 GPU_UI=1 DIRECT_KMS=1 PRESENT=SGX_DRM_KMS_DIRECT` i poprawny obraz UI.
- Nastepny krok: zweryfikować `CPU_UI=0 GPU_UI=1` i kolory UI na fizycznym PD10, po czym przejść do integracji YouTube.
