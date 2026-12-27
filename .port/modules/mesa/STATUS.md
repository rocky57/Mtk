# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-e9c81701`, `b323-ff454ee`)**: VDM ruszył (`vdm=400a5914/...`, `pds_pc=0029645c`), ale `TA_SUBMIT done: ret=-5 BIF=0000e000/01459000` (podwójne dodanie `PDS_EXEC_BASE=0x00a00000` + `0x00a59000`).
- **Zmieniono**:
  - `current/payload/module/pd10-sgx-probe.c` (`pd10_sgx_ioctl_ta_submit()`): zezwolono na `args->pds_va == 0`.
  - `current/payload/mesa/sgx_pd10_backend.c` (`pd10_kick()`): ustawiono `req.pds_va = 0U`.
- **Oczekiwane na urządzeniu**: brak `BIF_FAULT=01459000`, `TA_SUBMIT done: ret=0 irq=1 BIF=00008000/00000000`.
- **Następny krok**: weryfikacja `kernel-boot.log` i `mesa-probe.txt` po kolejnym boocie (`r3d_ret`, `CLEAR_RGB`).
