# PLAN KROKU: mesa (Stage 4B.3 — pewne patchowanie sgx_frame.c z asercją w CI)

## Obserwacja (`boot-51938896/mesa-probe.txt`, `b299-3dfb955`)
- Wróciło `MESA: error: sgx: no SGX kernel driver on fd 5 (pd10-sgx): -19`, ponieważ regex z `drmFreeVersion` nie trafił w `sgx_frame.c` (w `b298-fe8c929` prostszy regex na `mesa_loge` trafił i wywołał `[sgx_pd10] open ...`).

## Plan 1 małego kroku
1. W `current/payload/mesa/build-mesa.sh`:
   - Dopasować blok od `mesa_loge("sgx: no SGX kernel driver` aż do najbliższego `return NULL;` (`re.DOTALL`, bez zakładania `drmFreeVersion`).
   - Wstawić `if (sgxws_powervr_sgx_dev_create(fd_v, opt_v, &dev_v) == 0) goto pd10_dev_ok;` przed `mesa_loge` oraz `pd10_dev_ok:;` po `return NULL;`.
   - Jeśli `sgx_frame.c` nie zostanie zmodyfikowane, przerwać `build-mesa.sh` błędem (`sys.exit(1)`), żeby CI nigdy nie zbudowało niezałatanego `sgx_frame.c`.
