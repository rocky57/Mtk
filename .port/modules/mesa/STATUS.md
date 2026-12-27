# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-d06dd149`, `b326-fda8b2f`)**: `seq=2` (`64x64`) wywołało `Assertion 'v <= max' failed` w `pvr_packet_helpers.h:79` (alokacje `PDS`/`USSE` wyszły poza okno `1 MiB` / `512 KiB`).
- **Zmieniono (Krok 1 planu)**:
  - `current/payload/mesa/sgx_pd10_backend.c`: dodano pule `pds_pool` (`2 MiB` -> okno `1 MiB`) i `usse_pool` (`1 MiB` -> okno `512 KiB`) z sub-alokatorem w `pd10_bo_alloc()` oraz ochroną przed `munmap` w `pd10_bo_free()` / `pd10_dev_destroy()`.
- **Oczekiwane na urządzeniu**: brak `Assertion 'v <= max'`, `TA_SUBMIT done: ret=0 irq=1 BIF=00008000/00000000`, wejście w `render3d`.
- **Następne kroki (z `PLAN_KROKU.md`)**: Krok 2 (`render3d` i `CLEAR_RGB != 000000`), Krok 3 (`nano-home` / `mesa-gl.h` zamiast `CPU_SAFE`).
