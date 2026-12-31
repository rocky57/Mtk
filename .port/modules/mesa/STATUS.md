# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-fa10a088`, `b439-aa90913`)**:
  - `home.txt`: `clr=081021(1)` / `0a1122(1)` i **`rop=ef2021(1)` / `e82020(1)` PASS** (fixed `iter_shader` działa co do piksela na `RGB565` i `XR24`!).
  - `rbl=21175b(0)`, `grad=0a1122(0)`, `tex=000000(0)` FAIL → bezpieczny fallback `CPU_UI=1`.
- **Zmieniono**:
  - `current/payload/home/mesa-gl.h`: w `mesa_gl_verify_rendering()` dodano 3 izolujące pola (`traw`: czyste `texture2D` bez `uTint`/`sa`, `fsc`: skompilowany FS bez uniformów `sa`, `fsu`: skompilowany FS z 1 uniformem `sa` bez `GL_BLEND`).
  - `current/payload/module/pd10-sgx-probe.c`: dodano `pgprot_writecombine(vma->vm_page_prot)` w `pd10_sgx_bo_mmap()` dla dużych BO (`bo->pages`).
- **Oczekiwane na urządzeniu**: linia `[mesa-gl] verify ... traw=... fsc=... fsu=...` w `home.txt` jednoznacznie rozdzieli `DOUTT` vs kompilator USSE vs `sa_secondary` (`DOUTD`).
- **Następny krok**: commit → build CI → Full eMMC OTA → odczyt `traw`/`fsc`/`fsu` w `home.txt` i docelowy fix w `sgx_dri.so` / `pd10-sgx-probe.c`.
