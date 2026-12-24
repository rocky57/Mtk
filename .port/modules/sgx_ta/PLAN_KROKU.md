# Plan 1 kroku: sgx_ta (b195-279ea7c: wszystkie rejestry potwierdzone, nadal BIF=0000c002/0001f000)
- Hipoteza: `boot-76c7b5e0` (`b195-279ea7c`) potwierdził readback `648=031e0000`, `64c=031e0000`, `bif=00400000/00400000` oraz poprawne PTE (`00400/00413/00417/00419`), ale nadal mamy identyczny `BIF=0000c002/0001f000` i `pds_pc=0000000c` (`sp[12]`). Żeby jednym testem rozdzielić, czy fault `0x0001f000` pochodzi z **inicjalizacji VDM/DPM/TE**, czy dopiero z wykonania **`TA_STREAM` / `TA_STATE_PDS`**, musimy puścić pusty strumień VDM (`0xc0000000` = TERMINATE).
- Zakres: `current/payload/module/pd10-sgx-probe.c` (`pd10_sgx_ioctl_ta_submit`).
- Zmiana:
  1. W jednym przebiegu diagnostycznym przed `TA_KICK` zapisać `0xc0000000U` pod `bo_cpu + 0x100fcU` (wolna luka przed `TA_STREAM=0x10100U`), ustawić `EUR_CR_VDM_CTRL_STREAM_BASE` (`0x0238U`) na `bo_va + 0x100fcU`, a w `TA_REGS pre6` nie zmieniać żadnego innego rejestru.
  2. Jeśli `BIF=0000c002/0001f000` **zniknie** (brak fault lub `TA_IRQ=1` / `pds_pc=0`), winny jest **`TA_STREAM` / `TA_STATE_PDS` / `TA_STATE_DATA`**. Jeśli **zostanie**, fault pochodzi z **samego startu VDM/DPM/TE** (bez dotykania PDS).
  3. W `TA_REGS post` dopisać `use0/use10/pds` (`0x0a0c`, `0x0a34`, `0x0ab8`).
- Weryfikacja: host `python3 current/payload/module/test-sgx-policy.py`; na PD10 w `sgx-ta.txt` i `kernel-boot.log` sprawdzić `BIF`, `pds_pc` oraz `TA_IRQ` (Stage 6–9 nadal **PASS**).
