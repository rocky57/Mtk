# Plan 1 kroku (gpu)
- Hipoteza: Etap 4a+4b ZALICZONY na fizycznym PD10 (`PD10-USB-20261220-203214.log`, `BOOT_ID=4555bdc0`): `DRM_MODULE=LOADED`, `STAGE4B_DRM=1 DRM_MINOR=128`, `DRM_RENDER_NODES=1`, `DRM_RENDER_TEST=PASS ... BO1=00400000@021d5000 BO2=00401000@039e0000 PAGES=5->0`, brak zwiechy. Z dezasemblacji stockowego `libsrv_init.so` (`0x1778..0x1b00`) wynika, że `CLKGATECTL=0` wymusza `OFF` na subblokach, a aktywacja (`0x000aaa6a`/`0x002aaaaa`) odblokowuje PDS (`0x0AB8`/`0x0AC4`) i Event-DM USE (`0x0A48`) pod wyzwalacz `EUR_CR_EVENT_KICK` (`0x0AC0=1`).
- Zakres: `current/payload/module/pd10-sgx-policy.h`, `current/payload/module/pd10-sgx-probe.c`, `current/payload/module/test-sgx-policy.py`.
- Zmiana (Etap 4c — odblokowanie zegarów subbloków + pierwszy minimalny program PDS+USSE -> realne `IRQ=31` `SW_EVENT`):
  1. W `pd10-sgx-probe.c` po Etapie 3b ustawić `CLKGATECTL=0x000aaa6a` i `CLKGATECTL2=0x002aaaaa`, potwierdzić bezpieczny zapis/odczyt `USE_CODE_BASE[15]` (`0x0A48`), `PDS_EXEC_BASE` (`0x0AB8`) i `EVENT_KICKER` (`0x0AC4`).
  2. Zmapować w 2-poziomowym BIF MMU (`VA=0x00400000`/`0x00401000`) minimalny otwarty kod PDS (`DOUTU`+`HALT`) i USSE (ustawienie `SW_EVENT` + `END`), uzbroić `IRQ=31` z licznikiem `irq_sw_event`, wykonać kick `0x0AC0=1`, poczekać <=20 ms na przerwanie i posprzątać (`CLKGATECTL=0`, `SOFT_RESET`).
  3. Zaraportować wynik w `sgx_info` (`STAGE4C_RAN`, `CLKGATE_OK`, `PDS_BASE_OK`, `USE_BASE_OK`, `SW_EVT_IRQ`, `BIF_FAULT_4C`).
- Weryfikacja:
  1. Host: `test-sgx-policy.py` (kodowanie PDS/USSE + polityka `CLKGATECTL`, GCC i Clang).
  2. PD10: `STAGE4C_RAN=1`, `CLKGATE_OK=1`, `SW_EVT_IRQ=1`, `BIF_FAULT_4C=0`, przy zachowanym `DRM_RENDER_TEST=PASS`.
