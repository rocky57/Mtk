# PLAN KROKU: mesa (Stage 4B.3 — ustawienie mreq.version = PD10_SGX_ABI w BO_MMAP)

## Obserwacja (`boot-314a2c63/mesa-probe.txt`, `b303-10d6652`)
- `[sgx_pd10] bo_mmap heap=6 handle=1 rc=-22` (`-EINVAL`).
- Powód: `struct drm_pd10_sgx_bo_mmap` wymaga `mreq.version = PD10_SGX_ABI`, a `pd10_bo_alloc` zostawiało `mreq.version = 0`.

## Plan 1 małego kroku
1. W `current/payload/mesa/sgx_pd10_backend.c` w `pd10_bo_alloc` dodać `mreq.version = PD10_SGX_ABI;` przed `DRM_IOCTL_PD10_SGX_BO_MMAP`.
