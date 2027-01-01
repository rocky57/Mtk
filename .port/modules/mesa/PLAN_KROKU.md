# PLAN_KROKU — mesa (SGX531 `sa[9..12]` / `HT_OBJ_CTL`)

## Hipoteza
W `boot-41359198` (`b466-ba2e3c8`) wszystkie warianty `sa_secondary()` (`m0..m3`) dały `fsc=ff00ff`, co oznacza że na SGX531 albo `pds[1]` (`HT_OBJ_CTL = 0x20038000`) nie uruchamia/nie alokuje `sa` dla `pds[0]` (bit 29 vs 28 jak w stock `0x10030001`), albo `sgx_nir` z `SGX_DEBUG=nolit32` może ominąć `sa` dla stałych.

## Zakres
1. `current/payload/mesa/build-mesa.sh` (`sgx_frame530.c`):
   - Rozszerzyć `SGX_SA_MODE`:
     - `1`: `pds[1]` z b28 zamiast b29 (`(pds[1] & ~(3u << 28)) | (1u << 28)`),
     - `2`: `pds[1]` z `sa_alloc = 2` (`(pds[1] & ~(0xfu << 18)) | (2u << 18)`),
     - `3`: `SGX_SA_MODE=3` zostawia `pds[1]`, ale `sa_secondary` używa `pds[0] = clear_pds[0]` + `SGX_DEBUG=nolit32` w `mesa-gl.h`.
2. `current/payload/home/mesa-gl.h` (`mesa_gl_verify_rendering()`):
   - W `sa-matrix` przetestować `SGX_SA_MODE=1`, `2` oraz `SGX_DEBUG=nolit32` (`m3`) i zalogować `[mesa-gl] sa-matrix m1=... m2=... m3=...`.

## Weryfikacja
- Lokalnie: `bash -n current/payload/mesa/build-mesa.sh`, `python3 tools/pd10-quality.py`.
- Na sprzęcie (1 boot): `[mesa-gl] sa-matrix` w `home.txt` wskaże który bit `HT_OBJ_CTL` lub `nolit32` odblokowuje `fsc`.
