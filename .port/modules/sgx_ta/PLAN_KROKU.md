# Plan 1 kroku: sgx_ta (weryfikacja z libsrv_init.asm i pvrsrvkm.asm)
- Hipoteza: `pvrsrvkm.asm` (`SGXReset`) i `libsrv_init.asm` (`0x18f4`–`0x1a1c`) nie zapisują rejestrów `VDM`/`DPM`/`MTE` bezpośrednio — w DDK 1.8 robi to **uKernel** uruchamiany na `USE_CODE_BASE15` (`0xa48`). W `pd10_sgx_ioctl_ta_submit()` wywołujemy `SGX531_TA_KICK` (`0x0200`) bez zaprogramowania `VDM_CTRL_STREAM_BASE` / `DPM_*`, więc TA natychmiast (<2 ms) zgłasza `BIF_INT_STAT=0000c020`, `BIF_FAULT=00000000`, `ret=-5`.
- Zakres: `current/payload/module/pd10-sgx-probe.c` (`pd10_sgx_ioctl_ta_submit`), `current/payload/module/pd10-sgx-policy.h`.
- Zmiana:
  1. Potwierdzić z `libsrv_init.asm` (`0x186c`–`0x1a1c`) brakujące rejestry inicjalizacji bazy (`0x0110/0x0130/0x013c`, `0x04e8=0x100`, `0x0a00=0x7c000`, `0x0abc=0x40`, `0x0b30=0x100`, `0x0804=0xffff`, `0x0a6c=1`) — zapisać tylko te, które nie kolidują ze Stage 6–9.
  2. Dodać w `pd10_sgx_ioctl_ta_submit()` jednorazowy zrzut `TA_REGS` (bieżące wartości bloków `0x0200..0x023c` i `0x0600..0x0660` przed/po `TA_KICK`), żeby potwierdzić, które rejestry są wyzerowane po resecie.
  3. Kolejny krok (po zrzucie lub disasemblacji uKernela/USE): zaprogramować dokładny `VDM_CTRL_STREAM_BASE` i `DPM_*` przed `TA_KICK`.
- Weryfikacja: host `python3 current/payload/module/test-sgx-policy.py`; na PD10 sprawdzenie `TA_REGS` i `BIF_INT_STAT` w `sgx-stage6.txt` / `sgx-ta.txt` bez regresji w Stage 6–9.
