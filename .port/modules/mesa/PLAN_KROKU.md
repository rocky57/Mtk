# PLAN KROKU: mesa (Stage 4B.3 — dokończenie sgxws_dev_create po open_powervr_sgx)

## Obserwacja (`boot-c30d4660/mesa-probe.txt`, `b298-fe8c929`)
- `[sgx_pd10] open fd=5 get_param rc=0 core=0x01160000 rev=0x00010100` — backend PD10 został wywołany i zwrócił sukces!
- Zaraz potem następuje `Segmentation fault` (`MESA_SMOKE_EXIT=139`).
- Powód: nasz patch w `build-mesa.sh` wstawił `if (sgxws_powervr_sgx_dev_create(...) == 0) return dev_v;` przed `mesa_loge("sgx: no SGX kernel driver...")`, przez co `sgxws_dev_create()` wyszło przedwcześnie bez ustawienia `d->core`, `d->usse_base_index`, `d->slots` itd. (`d->core == NULL` -> SIGSEGV).

## Plan 1 małego kroku
1. W `current/payload/mesa/build-mesa.sh` zmienić patch w `sgx_frame.c`: zamiast `return dev_v;`, użyć `goto` lub `if (sgxws_powervr_sgx_dev_create(...) != 0)` tylko dla bloku błędu `mesa_loge`, tak aby przy `rc == 0` wykonanie przeszło dalej przez resztę `sgxws_dev_create()` (inicjalizację `d->core` itd.).
