# Plan naprawczy: mesa (punkty 1-3 do pełnego renderowania + nano-home)

## Krok 1 (bieżący patch): Pule `pds_pool` i `usse_pool` (`Assertion 'v <= max' failed`)
- **Cel**: Zamknąć `Assertion 'v <= max'` w `pvr_packet_helpers.h:79` i utrzymać wszystkie alokacje `PDS` w jednym wyrównanym oknie `1 MiB` oraz `USSE` w jednym wyrównanym oknie `512 KiB`.
- **Zmiana (`current/payload/mesa/sgx_pd10_backend.c`)**:
  - Dodać `pds_pool` (`2 MiB` -> okno `1 MiB` dla `PDSPIXEL`/`PDSVERTEX`) i `usse_pool` (`1 MiB` -> okno `512 KiB` dla `PIXSHADER`/`VTXSHADER`) z sub-alokatorem w `pd10_bo_alloc()` i ochroną przed `munmap` w `pd10_bo_free()` / `pd10_dev_destroy()`.
- **Oczekiwany efekt**: `TA_SUBMIT done: ret=0 irq=1 BIF=00008000/00000000`, przejście do `render3d` w `submit_job`.

## Krok 2 (kolejny po boocie): `render3d` w `submit_job` i `CLEAR_RGB != 000000`
- Po uzyskaniu `ta_ret=0` sprawdzić w `kernel-boot.log` wynik `pd10_sgx_ioctl_render3d()` (`r3d_ret`, `BIF`, `PBE_END`) oraz `CLEAR_RGB` w `mesa-probe.txt`.
- Dopasować w `pd10-sgx-probe.c` / `sgx_pd10_backend.c` parametry `rt_handle` / PBE / `use0_va` pod render 3D z Mesy.

## Krok 3 (finalny): `nano-home` na Mesie (`mesa-gl.h` / `sgx-present.h`)
- Po uzyskaniu `CLEAR_RGB != 000000` w `pd10-mesa-smoke`, sprawdzić logi `home.txt` / `sgx-nano-home.txt` i doprowadzić `mesa_gl_init(W, H)` w `nano-home` do `mesa_active=1` zamiast `RENDERER=CPU_SAFE`.
