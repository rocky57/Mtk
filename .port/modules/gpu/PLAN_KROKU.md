# Plan 1 kroku: gpu / opengl (FAZA6_CUBE_1024x600=FAIL — macrotile TA->3D)
- Hipoteza: W `boot-78a28c8e/sgx-ta.txt` (`b246-b33a065`) `FAZA6_ZBUFFER` (64×64) przeszedł, ale `FAZA6_CUBE_1024x600=FAIL` (`NZ=245760`, `ZERO=368640`, `MID=000000`, `Q=000000/000000/00001f/00001f`). Dwie sprzężone przyczyny w `pd10-sgx-probe.c`: (1) `EUR_CR_TE_MTILE1` (`pd10_sgx_ioctl_ta_submit:1917`) nie ma bitu 31 (`0x80000000U`, `NUMBER=16` macrotiles), więc TE działa w trybie 4 macrotili i przepełnia `mt_stride=160`; (2) `pd10_sgx_ioctl_render3d:856` nie czyści `BIT(31)` (`LAST_REGION`) na końcach macrotili `0..14` ani nie oznacza pustych slotów `0x00000000` (wiersze `38..39` w `my=3`) jako `INVALID|EMPTY` (`0x18000000U`).
- Zakres: `current/payload/module/pd10-sgx-probe.c` (`pd10_sgx_ioctl_ta_submit`, `pd10_sgx_ioctl_render3d`).
- Zmiana:
  1. W `pd10_sgx_ioctl_ta_submit`: dodać `0x80000000U` do `mt1` dla `ta_cols > 4 || ta_rows > 4` (zgodnie ze stockowym `sgx-ta.h:225` i `sgx531defs.h:824`).
  2. W `pd10_sgx_ioctl_render3d` (dla `n_tiles > 16U`): przeiterować `n_tiles` nagłówków w `ta_mem + rgn_off/4`: wpisy `hdr[0]==0 && hdr[1]==0` oznaczyć `0x18000000U` (`INVALID|EMPTY`), wyzerować `BIT(31)` dla `i < n_tiles - 1` i ustawić `BIT(31)` wyłącznie na `i == n_tiles - 1`.
- Weryfikacja (host): `test-sgx-policy.py`, `test-gles2-host.py`, `test-renderer.py`, `git diff --check`.
- Weryfikacja (PD10): `sgx-ta.txt` -> `FAZA6_CUBE_DBG NZ=614400 ZERO=0`, `MID != 000000`, `FAZA6_CUBE_1024x600=PASS`, `FAZA6_RESULT=PASS`.
