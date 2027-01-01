# Plan kroku: mesa (boot-2b90ec28)

- **Hipoteza**: W `boot-2b90ec28` (`b456-59c9742`) `fsc=ff00ff` i `fsu=00ff00` są identyczne jak w `b453` (same nasycone `00`/`ff`, brak wartości pośrednich `0.1`/`0.4`/`0.9`). Albo `sa_secondary()` nadal nie zapisuje `sa` na SGX531 (brakuje bitu 31 `0x80000000u` `LAST` na ostatnim `DOUTD`, który ma działający `pixel_event` `0x80000004`), albo `sgx_nir` (używany w `grad`/`tex`/`fsc`/`fsu`, ale NIE w `rop`/`rbl`/`traw`) ma błąd pakowania wyjścia.
- **Zakres**: `current/payload/mesa/build-mesa.sh` (`sgx_frame530.c`: `sa_secondary()`), `current/payload/home/mesa-gl.h` (`mesa_gl_verify`).
- **Zmiana**:
  1. W `build-mesa.sh` (`sa_secondary()`): na ostatnim `DOUTD` (`d == dmas - 1`) ustawić `0x80000000u` (bit 31 `LAST`, jak w działającym `pixel_event()` na SGX531).
  2. W `mesa-gl.h` (`mesa_gl_verify`): dodać sondę `fuv` (`gl_FragColor = vec4(vUv.x, vUv.y, 0.0, 1.0);` — `sgx_nir` z **0 SA**, w środku ma dać `~808000`), żeby w 1 boocie rozdzielić `sgx_nir` od `sa_secondary` DMA.
- **Weryfikacja**: `bash -n current/payload/mesa/build-mesa.sh`, `python3 current/payload/home/test-gpu-dl.py`; na PD10 `fuv=~808000`, `fsc=~19e533`, `fsu=~1966e5` i `ok=1` / `GPU_UI=1`.
