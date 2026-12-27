# Plan kroku diagnostyczno-naprawczego: mesa (`BIF_FAULT=01459000` / `PDS_EXEC_BASE`)

## Hipoteza
`BIF=0000e000/01459000` w `boot-e9c81701` wynika z podwójnego dodania bazy PDS: `SGX531_PDS_EXEC_BASE` wynosi `0x00a00000`, a strumień VDM z `sgx_frame.c` zawiera pełny VA programu PDS (`0x00a59000`), przez co sprzęt sumuje `0x00a00000 + 0x00a59000 = 0x01459000`.

## Zakres zmian
1. `current/payload/module/pd10-sgx-probe.c` (`pd10_sgx_ioctl_ta_submit()`, ~L1821): zezwolić na `args->pds_va == 0` (usunąć warunek `!args->pds_va`), aby `SGX531_PDS_EXEC_BASE` mogło wynosić `0` dla pełnych VA z Mesa `sgx`.
2. `current/payload/mesa/sgx_pd10_backend.c` (`pd10_kick()`): ustawić `req.pds_va = 0U`.

## Weryfikacja
- Host: `python3 current/payload/mesa/test-mesa-build-policy.py`.
- Sprzęt: w `kernel-boot.log` dla `ta=13` brak `BIF_FAULT=01459000`, oczekiwane `TA_SUBMIT done: ret=0 irq=1 BIF=00008000/00000000`.
