# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-791174c6`, `b338-04b1d19`)**: `bo_create heap=0 size=6815744 rc=-12` (`-ENOMEM` z `dma_alloc_coherent` dla `size > 4 MiB`).
- **Zmieniono**:
  - `current/payload/module/pd10-sgx-probe.c`: dodano ścieżkę stronnicowaną (`alloc_page` + `vmap` + `page_to_phys` w BIF MMU + `vm_insert_page` + `vunmap`/`__free_page`) dla BO o `size > 4 MiB`.
- **Oczekiwane na urządzeniu**: brak `bo_create heap=0 size=6815744 rc=-12` i `context creation failed` w `mesa-probe.txt`; przejście `nano-home` za `step=surf_ok` do `step=ctx_ok` / `RENDERER=MESA_GLES2`.
- **Następny krok**: build CI/OTA i weryfikacja `mesa-probe.txt`, `home.txt` i `kernel-boot.log`.
