# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-dfc449fa`, `b440-ece82ab`)**:
  - `home.txt`: `clr=0a1122(1)`, `rop=e82020(1)` (`ef2021` RGB565) i **`traw=00ff00` (czyste teksturowanie `DOUTT`) PASS**, natomiast wszystkie 5 testów ze skompilowanym FS + `sa_secondary()` (`rbl`, `grad`, `tex`, `fsc`, `fsu`) FAIL.
- **Zmieniono**:
  - `current/payload/module/pd10-sgx-probe.c`: w `pd10_sgx_run_hw()` dla `s->ht_cur.active` zachowano sprzętowe wartości z resetu SGX531 dla `DMS_G2/G3/G4`, `USE_G0` i `PDS_KICK_SZ` (jak w `sgx530_init_regs`) + jednorazowy log `HT_RESET_REGS`.
- **Oczekiwane na urządzeniu**: `[mesa-gl] verify ... rbl=... grad=... tex=... fsc=... fsu=... ok=1` w `home.txt` oraz wpis `HT_RESET_REGS` w `kernel-boot.log`.
- **Następny krok**: commit → build CI → Full eMMC OTA → weryfikacja `home.txt` i `kernel-boot.log` na PD10.
