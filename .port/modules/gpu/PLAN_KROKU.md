# Plan 1 kroku: gpu / opengl (FAZA6_CUBE_1024x600: rgn_compact -> INVALID|EMPTY)
- Hipoteza: W `boot-4321e43c` (`b252-6d43e99`) podniesienie timeoutu do `1200 ms` nie pomogło (`wait_3d timeout: 1200ms large=1`, `ret=-110`, `evt=00000000/00000008`, `pds_pc=00020410`, `pbe_emit=00000000`, `NZ=552960`, `ZERO=61440`), a nowy log ujawnił dokładną przyczynę: `Stage 6 rgn_compact: out=2304/2560`. Kompaktowanie (pomijanie `w0==0 && w1==0`) w `pd10-sgx-probe.c:860-881` przesuwa nagłówki między macrotilami i usuwa `256` pustych slotów z siatki `2560`, przez co ISP nie kończy ramki (`PBE_END=0`).
- Zakres: `current/payload/module/pd10-sgx-probe.c` (`pd10_sgx_run_hw`, pętla `n_tiles > 16U`).
- Zmiana (1 mały krok):
  1. Zamiast kompaktowania `rgn`: przejść po wszystkich `n_tiles` (`0..n_tiles-1`) w miejscu — dla `w0==0 && w1==0` wpisać `0x18000000U` (`INVALID|EMPTY`), wyzerować `BIT(31)` na każdym elemencie `ti < n_tiles - 1` i ustawić `BIT(31)` wyłącznie na `ti == n_tiles - 1`.
  2. Zachować jednorazowe logowanie liczby oznaczonych pustych slotów (`rgn_empty: %u/%u`).
- Weryfikacja (host): `test-sgx-policy.py`, `test-gles2-host.py`, `git diff --check`.
- Weryfikacja (PD10): `sgx-ta.txt` -> brak `GLES2_RENDER3D_FAIL`, `NZ=614400 ZERO=0`, `GLERR=0x0`, `FAZA6_CUBE_1024x600=PASS`, `FAZA6_RESULT=PASS`.
