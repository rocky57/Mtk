# Plan 1 kroku: sgx_ta (test VDM_CTRL_STREAM_BASE na 0x0218 po zrzucie TA_REGS)
- Hipoteza: W `boot-05c821dd` (`b189-0a916b1`) wszystkie rejestry `0x0200..0x0224` oraz `0x0600..0x063c` (poza `0x0614=0x2000`) są po resecie równe `0x00000000`, a 6 rejestrów z `libsrv_init.asm` nie zmieniło błędu `BIF=0000c020/00000000` (READ fault na VA `0x00000000`). Najbliższym kandydatem na `VDM_CTRL_STREAM_BASE` w bloku `0x0200` jest `0x0218` (poniżej niezerowych rejestrów limitów `0x0228/0x022c=0x1ff`, `0x023c=0x100`).
- Zakres: `current/payload/module/pd10-sgx-probe.c` (`pd10_sgx_ioctl_ta_submit`).
- Zmiana:
  1. Zapisać `bo_va + 0x10100U` (`TA_STREAM`) do `sgx + 0x0218U` przed `SGX531_TA_KICK` (i wyzerować `0x0218U` przy sprzątaniu po ioctl).
  2. Wypisać odczyt zwrotny `0x0218` w `TA_REGS pre` oraz dodać krótki log `TA_REGS post: 200..224` po `TA_KICK`.
- Weryfikacja: host `python3 current/payload/module/test-sgx-policy.py`; na PD10 w `sgx-stage6.txt` sprawdzić, czy `0x0218` przyjmuje wartość `00410100` i czy `BIF_INT_STAT` / `BIF_FAULT` przestaje wskazywać na `0x00000000` (bez regresji Stage 6–9).
