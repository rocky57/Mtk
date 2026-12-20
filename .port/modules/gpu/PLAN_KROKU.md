# Plan 1 kroku (gpu)
- Hipoteza: W `PD10-USB-20261220-223941.log` (`BOOT_ID=f170b3ff`, L71–75) **Etap 4c-2 ZALICZONY w 100%**: `CLKGATE_OK=1` (`00055555/00001555/00187fff`), `USE_BASE0=00d1a5e2` (bez zwiechy AXI!), `USE15=03004010(1)`, `PDS_EXEC=00400000(1)`, `KICKER=00400000(1)`, `BIF_4C=00008000(1)`, `DRM_RENDER_TEST=PASS`. Przy `STAGE4D_KICK=1` `BIF_4D` było czyste (`00008000/00000000`), ale `PDS_PC=00000000->00000000` i `IDLE_4D=0` (bo `FORCE_ON` trzyma `MMSYS2+0x518=0`) nie rozstrzygają, czy PDS wykonał `HALT` w ~5 ns, czy czekał na rejestry EDM (`0x0ABC`/`0x0A68`/`0x0A6C`/`0x0A00` z `libsrv_init.so`).
- Zakres: `current/payload/module/pd10-sgx-policy.h`, `current/payload/module/pd10-sgx-probe.c`, `current/payload/module/test-sgx-policy.py`.
- Zmiana (Etap 4d-2 — jednoznaczny dowód sprzętowego fetchu PDS z DRAM przez BIF MMU):
  1. W `pd10-sgx-probe.c` zaprogramować brakujące rejestry EDM ze stockowego `libsrv_init.so` (`0x0ABC=0x40`, `0x0804=0xffff`, `0x0A00=0x7c000`, `0x0A68=0`, `0x0A6C=1`) i użyć `CLKGATECTL=AUTO` (`0x000aaa6a`/`0x00002aaa`) po weryfikacji 4c, aby sprawdzić realny `IDLE_4D=1`.
  2. Wykonać Kick 1 na zmapowane `VA=0x00400000` (`PDS HALT=0xaf000000`) -> musi być `BIF_4D=0` (brak page faultu) + `IDLE_4D=1`.
  3. Zaraz po nim wykonać kontrolowany Kick 2 na **niezmapowane** `VA=0x00800000` -> jeśli `BIF_FAULT_PROBE == 0x00800000` (realny BIF page fault z PDS), mamy 100% dowód fetchu instrukcji GPU z DRAM przez BIF+LARB3+GDC; potem natychmiast `SOFT_RESET` i czyszczenie rejestrów.
- Weryfikacja:
  1. Host: `test-sgx-policy.py` (GCC i Clang), `git diff --check`.
  2. PD10: `STAGE4D_KICK=1` (Kick 1: `BIF_4D` fault=0, `IDLE_4D=1`), `PROBE_FAULT=00800000` (Kick 2 potwierdza żywy fetch PDS przez BIF), `POST_RST_IDLE=1`, `DRM_RENDER_TEST=PASS`.
