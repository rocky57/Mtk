# PLAN KROKU: mesa (Stage 4B.3 — przekazanie request_base, use0_va, use10_va w pd10_kick)

## Obserwacja (`boot-691bb153/mesa-probe.txt`, `b306-ea3c03b`)
- `[sgx_pd10] kick seq=2 ta=4 rt=16 64x64 rc=-22 fence=0` — `ta_handle=4` i `rt_handle=16` są już poprawne, ale `DRM_IOCTL_PD10_SGX_SUBMIT_JOB` nadal zwraca `-22` (`-EINVAL`), ponieważ `req.request_base`, `req.use0_va` i `req.use10_va` były zerowe.

## Plan 1 małego kroku
1. W `current/payload/mesa/sgx_pd10_backend.c` w `pd10_kick()` ustawić:
   - `req.request_base = c->dev->heap_base[SGX_HEAP_GENERAL] & ~0xFFFFFU;`
   - `req.use0_va = c->dev->heap_base[SGX_HEAP_PIXSHADER];`
   - `req.use10_va = c->dev->heap_base[SGX_HEAP_VTXSHADER];`
