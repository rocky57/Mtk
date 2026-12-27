# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-0596c991`, `b324-c0891d7`)**: `pds=0` dało `BIF_FAULT=00000000` (`pds_pc=00000000`); `SGX531_PDS_EXEC_BASE` wymaga niezerowej bazy `1 MiB` zsynchronizowanej z `heap_base[SGX_HEAP_PDSPIXEL/PDSVERTEX]`.
- **Zmieniono**:
  - `current/payload/mesa/sgx_pd10_backend.c` (`pd10_bo_alloc()`): ustawiono `d->heap_base[SGX_HEAP_PDSPIXEL/PDSVERTEX] = kb->gpu_va & ~0xFFFFFU`.
  - `current/payload/mesa/sgx_pd10_backend.c` (`pd10_kick()`): ustawiono `req.pds_va = c->dev->heap_base[SGX_HEAP_PDSVERTEX]` (z fallbackiem `c->pds_pix.bo.va & ~0xFFFFFU`).
- **Oczekiwane na urządzeniu**: `TA_SUBMIT done: ret=0 irq=1 BIF=00008000/00000000 pds_pc > 0`.
- **Następny krok**: weryfikacja `kernel-boot.log` i `mesa-probe.txt` po kolejnym boocie (`r3d_ret`, `CLEAR_RGB`).
