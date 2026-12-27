# PLAN KROKU: mesa (Stage 4B.3 — rozdzielenie ta_ret=-5: prawdziwe pds_va/use0_va/use10_va)

## Obserwacja (`boot-f28eaed0/kernel-boot.log`, `b318-0845c4b`)
- `ta_submit -EIO: ta=13 req=0xe00000 pds=0xe85000 u0=0xe85000 u10=0xe85000`
- `pds`, `use0` i `use10` wskazywały na wyzerowany początek `ta_scratch` (`0xe85000`), zamiast na prawdziwe bufory PDS/USSE Mesy.

## Plan 1 małego kroku
1. W `current/payload/mesa/sgx_pd10_backend.c` w `pd10_kick()` przywrócić `req.pds_va = c->pds_pix.bo.va`, `req.use0_va = c->dev->heap_base[SGX_HEAP_PIXSHADER]`, `req.use10_va = c->dev->heap_base[SGX_HEAP_VTXSHADER]` (prawdziwe bufory Mesy).
