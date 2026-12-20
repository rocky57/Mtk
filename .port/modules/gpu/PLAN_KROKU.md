# Plan 1 kroku (gpu)
- Hipoteza: Na PD10 (`PD10-USB-20261220-221220.log`, L82) `CLKGATECTL=0x00055555` + `CLKGATECTL2=0x00001555` (14-bit) już odblokowały wszystkie 17 zegarów subbloków (`CLKGATESTATUS=00187fff`) bez zwiechy. Ze stockowego `libsrv_init.so` (`0x162c0`, `0x19b0..0x19dc`) i `pvrsrvkm.ko` (`0x176a8`) mamy zweryfikowany co do bitu pojedynczy rozkaz `PDS HALT = 0xaf000000`, inwalidację cache PDS (`0x0B30=0x100`) i wyzwalacz `EUR_CR_EVENT_KICK` (`0x0AC0=1`), więc możemy w jednym kroku połączyć korektę maski `0x00001555` (4c-2) z pierwszym prawdziwym kickiem PDS z DRAM przez BIF MMU (4d-1) bez zgadywania opkodów USSE.
- Zakres: `current/payload/module/pd10-sgx-policy.h`, `current/payload/module/pd10-sgx-probe.c`, `current/payload/module/test-sgx-policy.py`.
- Zmiana (połączony Etap 4c-2 + 4d-1):
  1. Zostawić korektę `PD10_SGX_CLKGATECTL2_RUN = 0x00001555U` i warunek `s4c_clkstat != 0U`; dodać stałe `PD10_SGX_PDS_INST_HALT = 0xaf000000U`, `SGX531_PDS_INV = 0x0B30`, `SGX531_EVENT_KICK = 0x0AC0`.
  2. Wypełnić zmapowaną w 2-poziomowym BIF MMU stronę `pg_cpu` (`VA=0x00400000`) instrukcjami `0xaf000000U` (`PDS HALT`), wykonać `wmb()` + `BIF INVALDC` + `PDS_INV (0x0B30=0x100)`.
  3. Po potwierdzeniu zapisu/odczytu `USE15`/`PDS_EXEC`/`KICKER` i czystego `BIF_INT_STAT`, wykonać `writel(1U, sgx + SGX531_EVENT_KICK)`, odczekać do 2 ms i odczytać `PDS_PC` (`0x0B2C`), `BIF_INT_STAT`/`BIF_FAULT`, `EVENT_STATUS`, `BIF_MEM_REQ` oraz `MMSYS2+0x518` (idle), a potem czysto wygasić zegary i `SOFT_RESET`.
- Weryfikacja:
  1. Host: `test-sgx-policy.py` (GCC i Clang), `git diff --check`.
  2. PD10: `CLKGATE_OK=1`, `USE15=03004010(1)`, `PDS_EXEC=00400000(1)`, `KICKER=00400000(1)`, `STAGE4D_KICK=1`, `BIF_4D` bez błędu (fault=0), `DRM_RENDER_TEST=PASS`.
