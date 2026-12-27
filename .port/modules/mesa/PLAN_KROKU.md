# PLAN KROKU: mesa (Stage 4B.3 — okno 512 KiB dla USSE + walidacja mmap w bo_alloc)

## Obserwacja (`boot-11b62f11/mesa-probe.txt`, `b301-86d3f57`)
- `eglInitialize()` i `ctx_init` przeszły! (`[sgx_pd10] open ...`, `[sgx_pd10] ctx_init ctx=0x511500`).
- Następnie:
  `MESA: info: sgx: program code past the first 512 KiB window (vertex heap)`
  `Segmentation fault` (`MESA_SMOKE_EXIT=139`).
- Powód: `heap_base[SGX_HEAP_PIXSHADER/VTXSHADER]` było na sztywno `0x00400000U`, podczas gdy `pd10-sgx-probe.ko` przydziela `gpu_va` w okolicach `0x00b23000` (offset > 512 KiB). Dodatkowo `pd10_bo_alloc` nie zwracało błędu, gdy `mmap` się nie powiodło (`bo->map == NULL`).

## Plan 1 małego kroku
1. W `current/payload/mesa/sgx_pd10_backend.c` w `pd10_bo_alloc`:
   - Zwracać błąd, jeśli `DRM_IOCTL_PD10_SGX_BO_MMAP` lub `mmap()` się nie powiedzie (nigdy nie zwracać `0` z `bo->map == NULL`).
   - Dla `SGX_HEAP_PIXSHADER` i `SGX_HEAP_VTXSHADER`: przy pierwszym przydziale na tym heapie ustawić `d->heap_base[heap] = kb->gpu_va & ~0x7FFFFU` (wyrównanie do 512 KiB), aby `gpu_va - heap_base` mieściło się w oknie 512 KiB.
