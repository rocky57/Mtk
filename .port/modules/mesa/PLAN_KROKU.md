# PLAN KROKU: mesa (Stage 4B.3 — diagnoza wyrównania VA w pd10_kick)

## Obserwacja (`boot-ab8a3f7e/mesa-probe.txt`, `b310-a317026`)
- `ta_scratch` (`ta=13`) działa, ale `DRM_IOCTL_PD10_SGX_SUBMIT_JOB` nadal zwraca `rc=-22` (`-EINVAL`).

## Plan 1 małego kroku
1. W `current/payload/mesa/sgx_pd10_backend.c` w `pd10_kick()` dodać do logu wartości `req.request_base`, `req.pds_va`, `req.use0_va`, `req.use10_va`, żeby zobaczyć, który parametr nie spełnia walidacji w `pd10_sgx_ioctl_ta_submit()` / `pd10_sgx_ioctl_render3d()`.
