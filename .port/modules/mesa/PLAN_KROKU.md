# Plan kroku: mesa (fix r3d_ret=-22 1024x600 + fix drm_gem WARN + dump niezerowych BO Mesy)

- **Log sprzętowy**: `boot-0e5a3100` (`b361-772f7d1`):
  - `pd10-mesa-mini` (`PID 1521`) i `nano-home` (`PID 1350`) obie dostawały `submit_job: r3d_ret=-22 rt=6/9/10 1024x600` → `FAZA2 RECOVER` na każdej klatce (stąd czarny ekran w `pd10-mesa-mini` i głodzenie 1-rdzeniowego CPU → 15 s rozwijania paska w `nano-home`).
  - `vdm_scan size=397312 first_nz_off=0xffffffff` pokazał, że `c->vdm.bo` jest całkowicie zerowe mimo `36/40 objects` (Mesa `sgx_frame530.c` zapisuje obiekty ISP/Region w innych BO, nie w `c->vdm.bo`).
  - Dodatkowo `pd10_sgx_bo_mmap()` dla BO > 4 MiB rzucało `WARNING at drm_gem.c:1056` (brak `VM_MIXEDMAP | VM_DONTEXPAND | VM_DONTDUMP`).
- **Root cause (`r3d_ret=-22`)**: `pd10_layout(1024, 600)` wymaga `target_bytes = 1024*38*16*4+4096 = 2,494,464 B`, a render-target BO Mesy dla `1024x600` RGBA8888 ma dokładnie `2,457,600 B` (`pd10-sgx-probe.c:1274` `bo->size < target_bytes` → `-EINVAL`).
- **Zakres**:
  - `current/payload/module/pd10-sgx-probe.c` (`pd10_draw:1241`, `pd10_sgx_bo_mmap:358`)
  - `current/payload/mesa/sgx_pd10_backend.c` (`pd10_kick`: 1-razowy dump niezerowych BO z `kd->bos` dla klatki z obiektami)
  - `current/payload/home/pd10-mesa-mini.c` (unbuffered `stdout`/`stderr` + log po 1. klatce)
- **Zmiana (1 krok)**:
  1. W `pd10_draw()`: dla `has_ta_layout` ustawić `target_bytes = tw * th * 4U` (`2,457,600 B`), a w `pd10_sgx_bo_mmap()` dla `bo->pages` dodać `vma->vm_flags |= VM_DONTEXPAND | VM_DONTDUMP | VM_MIXEDMAP;` i `vmf_insert_mixed()` (lub `remap_pfn_range`), usuwając `-22`, `FAZA2 RECOVER` i `drm_gem` WARN.
  2. W `sgx_pd10_backend.c` (`pd10_kick`): dla `seq <= 2` zalogować listę niezerowych BO z `kd->bos` (`va`, `size`, pierwsze niezerowe słowa), żeby ustalić gdzie `sgx_frame530.c` zapisało komendy ISP/Region/PDS/USSE dla `10/36 objects`.
  3. W `pd10-mesa-mini.c`: wyłączyć buforowanie `stdout`/`stderr` i wypisać status po 1. klatce.
- **Weryfikacja**: Host (`test-mesa-build-policy.py`, `test-sgx-ui.py`, `git diff --check`); PD10: `submit_job: r3d_ret=0 1024x600`, brak `FAZA2 RECOVER` i `drm_gem` WARN, obecny `mesa-mini.txt` oraz dump BO Mesy w `home.txt`.
