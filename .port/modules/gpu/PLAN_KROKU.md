# Plan 1 kroku: gpu / opengl (FAZA6_CUBE_1024x600: TIMEOUT -110 po 90% klatki)
- Hipoteza: W `boot-428c2533/sgx-ta.txt` (`b249-5e756eb`) fix z `32d7e33` dał ogromny skok: `NZ=245760 -> 552960` (dokładnie 90% z 614400), `Q=00001f/00001f/00001f/00001f`, a środek sześcianu 3D wyrenderował się poprawnie (`MID=ff3333/ff3333/ffd91a`). Wszystkie 3 klatki kończą się jednak `GLES2_RENDER3D_FAIL errno=110 irq=0 bif=00008000/00000000` (`kernel-boot.log`: `evt=00000000/00000008 pds_pc=00020410 pbe_emit=00000000 t414=00000100`) — `pd10_sgx_wait_3d` ma twardy limit `400 ms` dla `large=true` (`pd10-sgx-probe.c:620`) lub ISP staje na ostatnich `240` tile'ach (`ZERO=61440`) po kompakcji `rgn` (`pd10-sgx-probe.c:856`).
- Zakres: `current/payload/module/pd10-sgx-probe.c` (`pd10_sgx_wait_3d`, `pd10_sgx_run_hw`).
- Zmiana (1 mały krok diagnostyczno-naprawczy):
  1. W `pd10_sgx_wait_3d:620`: podnieść timeout dla `large=true` z `400` do `1200 ms` i zalogować faktyczny czas (`ms`) oraz liczbę skompaktowanych regionów `out`/`n_tiles`.
  2. Jeśli po `1200 ms` nadal `-110` z `ZERO=61440`: przestać kompaktować `rgn` i zamiast tego nadpisać puste sloty (`w0==0 && w1==0`) wartością `0x18000000U` (`INVALID|EMPTY`) z czyszczeniem pośrednich `BIT(31)` (spójnie z 4×4 macrotiles).
- Weryfikacja (host): `test-sgx-policy.py`, `test-gles2-host.py`, `test-renderer.py`, `git diff --check`.
- Weryfikacja (PD10): `sgx-ta.txt` -> brak `GLES2_RENDER3D_FAIL`, `NZ=614400 ZERO=0`, `GLERR=0x0`, `FAZA6_CUBE_1024x600=PASS`, `FAZA6_RESULT=PASS`.
