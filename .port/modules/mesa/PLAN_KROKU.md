# Plan kroku diagnostyczno-naprawczego: mesa (`b332-c352edf` nadal `SGX545` + `egl_init_ok` w `nano-home`)

## Hipoteza
1. W `boot-42a72605` (`b332-c352edf`) `mesa-probe.txt` nadal raportuje `PowerVR SGX545 (ISP counters)` — regex w `build-mesa.sh` nie dopasował tablicy `sgx_cores[]` i zostawił `idx=0`.
2. W `home.txt` `nano-home` dochodzi do `[mesa-gl] step=egl_init_ok` i zatrzymuje się przed `egl_current_ok` (na `eglChooseConfig`, `gbm_surface_create` lub `eglCreateContext`).

## Zakres zmian
1. `current/payload/mesa/build-mesa.sh`: poprawić wyszukiwanie wpisu `531`/`530`/`535` w `sgx_core.c` (elastyczniejszy parser bez `\n\};` + wydruk znalezionych nazw rdzeni w logu buildu).
2. `current/payload/home/mesa-gl.h`: dodać `step=cfg_ok`, `step=surf_ok`, `step=ctx_ok` z `fflush(stderr)` między `egl_init_ok` a `egl_current_ok`.

## Weryfikacja
- Host: `bash -n current/payload/mesa/build-mesa.sh && python3 current/payload/mesa/test-mesa-build-policy.py && python3 current/payload/home/test-sgx-ui.py`.
- Sprzęt: w `home.txt` dokładny krok po `egl_init_ok`, a w `mesa-probe.txt` właściwy `RENDERER`.
