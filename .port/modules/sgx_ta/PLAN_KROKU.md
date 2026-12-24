# Plan 1 kroku: sgx_ta (b194-d10b280: pds_pc=0x0c, BIF=0000c002/0001f000 bez zmian)
- Hipoteza: W `boot-477b8e3b` (`b194-d10b280`) **PDS wykonał kod (`pds_pc=0000000c`)**, a DPM pozostał pusty (`dpm700/70c/710/724/734=0`, `dpm738=1` IDLE); błąd `BIF=0000c002/0001f000` (READ fault, bit `0x0002`, adres `0x0001f000` = strona 31 bez bazy `0x00400000`) nie zmienił się po zapisie `0x0648/0x064c/0x0224`. W `pd10_sgx_ioctl_ta_submit()` nadal nie ustawiamy `EUR_CR_BIF_3D_REQ_BASE` (`0x0CAC`) i `EUR_CR_BIF_ZLS_REQ_BASE` (`0x0CB0`) — oba zostają na `0` — oraz nie odczytujemy `0x0C90`/`0x0CAC`/`0x0648`/`0x064C` w logu `TA_REGS`.
- Zakres: `current/payload/module/pd10-sgx-probe.c` (`pd10_sgx_ioctl_ta_submit`).
- Zmiana:
  1. Ustawić `writel(args->request_base, sgx + SGX531_BIF_3D_REQ_BASE)` (`0x0CAC`) oraz `writel(args->request_base, sgx + SGX531_BIF_ZLS_REQ_BASE)` (`0x0CB0`) i wyzerować oba w cleanup.
  2. W logu `TA_REGS pre6` dopisać odczyt `0x0C90`, `0x0CAC`, `0x0648`, `0x064C`.
- Weryfikacja: host `python3 current/payload/module/test-sgx-policy.py`; na PD10 w `sgx-ta.txt` i `kernel-boot.log` sprawdzić, czy `BIF=0000c002/0001f000` znika lub przesuwa się, czy `0x0C90/0x0CAC/0x0648/0x064C` przyjmują wartości oraz stan `pds_pc`/`dpm700..738` (Stage 6–9 nadal **PASS**).
