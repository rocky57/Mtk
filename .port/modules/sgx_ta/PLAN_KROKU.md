# Plan 1 kroku: sgx_ta (TA_SUBMIT=PASS! Teraz weryfikacja regionu TA -> ISP/3D)
- Hipoteza: W `boot-99098cf1` (`b200-f613061`) sprzętowy **Tile Accelerator (TA) przeszedł w 100%** dwukrotnie z rzędu: `TA_SUBMIT=PASS`, `ERRNO=0`, `TA_IRQ=1`, `EVENT=80002000`, `BIF=00008000/00000000`, `clkstat=00000008`, `pds_pc=0000580c` (`0x5800*4 = 0x16000 = TA_END_PDS` — VDM wykonał wszystkie 4 etapy PDS: state → vertex → flush → end). Teraz trzeba sprawdzić, czy TA faktycznie zapisał **niezerowy nagłówek regionu / tail pointers** pod `bo + 0x1d000` (`TE_PSGREGION_BASE`), `bo + 0x1e000` (`TE_TPC_BASE`) i `bo + 0x20000` (`TA_POOL`), zanim podepniemy go do Stage 6–8 (`ISP_RGN_BASE`).
- Zakres: `current/payload/gpu/pd10-sgx-test.c` (`prepare_ta` po `DRM_IOCTL_PD10_SGX_TA_SUBMIT`).
- Zmiana:
  1. Po `TA_SUBMIT=PASS` wykonać `DRM_IOCTL_PD10_SGX_BO_READ` i zalogować pierwsze 8 słów z `0x1d000` (`PSGREGION`), `0x1e000` (`TPC`), `0x10000` (`DPM_DESC`) oraz licznik niezerowych słów w `TA_POOL` (`0x20000..0x320000`).
- Weryfikacja: host `python3 current/payload/module/test-sgx-policy.py`; na PD10 w `sgx-ta.txt` potwierdzić niezerowe wyjście TA gotowe do podpięcia pod Stage 6–8 `ISP_RGN_BASE`.
