# Plan kroku: mesa (SGX531, Linux 5.19)

- **Log sprzętowy**: `boot-791174c6` (`b338-04b1d19`, `RUNTIME_REVISION=v32.21`)
- **Hipoteza**: Podniesienie `PD10_SGX_BO_MAX_SIZE` do `8 MiB` przeszło walidację `-22`, ale `dma_alloc_coherent()` w `pd10_sgx_ioctl_bo_create()` dla `heap=0 size=6815744` (`~6.5 MiB`) zwraca `-12` (`-ENOMEM`) w `__alloc_pages` / `remap_allocator_alloc` (przekroczony `MAX_ORDER=11` buddy allocatora na ARMv7 bez CMA).
- **Zakres**:
  - `current/payload/module/pd10-sgx-probe.c` (`struct pd10_sgx_bo`, `pd10_sgx_mmu_map_bo`, `pd10_sgx_ioctl_bo_create`, `pd10_sgx_gem_free`, `pd10_sgx_ioctl_bo_mmap`)
- **Zmiana (1 mały krok)**:
  - Dla BO o `size > 4 MiB` (albo dla wszystkich BO w `bo_create`) alokować strony 4 KiB (`alloc_page(GFP_KERNEL | __GFP_ZERO)` / tablica `struct page **pages` + `vmap()`), zamiast jednego ciągłego bloku `dma_alloc_coherent()`.
  - W `pd10_sgx_mmu_map_bo()` mapować każdą stronę przez `page_to_phys(pages[i])` do PTE BIF MMU (SGX531 i tak ma 2-poziomowe MMU `PD -> PT -> 4 KiB`).
  - W `pd10_sgx_gem_free()` i `pd10_sgx_ioctl_bo_mmap()` obsłużyć zwolnienie `vunmap()`/`__free_page()` oraz `vm_insert_page()`.
- **Weryfikacja**:
  - Na hoście: `python3 current/payload/mesa/test-mesa-build-policy.py` (oraz build modułu w CI).
  - Na urządzeniu: w `mesa-probe.txt` brak `bo_create heap=0 size=6815744 rc=-12` i brak `context creation failed`; w `home.txt` przejście za `step=surf_ok` do `step=ctx_ok` / `RENDERER=MESA_GLES2`.
