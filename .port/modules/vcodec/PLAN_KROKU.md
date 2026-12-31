# Plan kroku: vcodec (M18: naprawa PRZ0 CFG/rozmiarów i I420 CON)

- Hipoteza (`boot-74f5f501`, `b409-99fd232`): wszystkie 4 testy `M17_*` dały `P0=04400440` (`YUV(0,0,0)->RGB565`), a `SCALE2X` zatrzymał się po 1 linii (`PIX_NZ=64`, `PRZ0=0x3`). Disassembly `libmhalmdp.so` (`RESZ_I::_Config`, `CalcLBMAX`, `MdpDrvColorFormatInfoGet`, `ROTDMA_I::_Config`) wykazało 4 błędy: (1) `prz0+0x00=0x3000` miało `LBMAX=0` i brak bitów `0x0e40` (stock: `0x01e00e40`), przez co `PRZ0` emitował zera `(0,0,0)`; (2) `prz0+0x10` (INPUT `16x16`) i `prz0+0x14` (OUTPUT `out_sz`) były zamienione, a `ratio` dla `16->32` to `((15<<20)+15)/31=0x0007bdf8`; (3) `I420` wymaga `RDMA0 CON=0x8a69f085` (V-sub=2), nie `0x8569f085` (`YUV422P`); (4) `rot+0x200` to tryb HW-trigger (`0` dla mem2mem), nie przełącznik CSC.
- Zakres: `current/payload/module/pd10-vcodec-drv.c` (`pd10_mdp_rotdma_start`, `pd10_vcodec_selftest_mdp_brz`).
- Zmiana:
  1. W `pd10_vcodec_selftest_mdp_brz` dla aktywnego `PRZ0`: ustaw `prz0+0x00 = 0x01e00e40U` (`LBMAX=0x1e0<<16 | 0x0e40`), zamień `+0x10 = (16<<16)|16` (INPUT) i `+0x14 = (out_sz<<16)|out_sz` (OUTPUT), `ratio = (out_sz==32) ? 0x0007bdf8U : 0x00100000U`.
  2. W `pd10_mdp_rotdma_start` zawsze zapisuj `rot+0x200 = 0U` (mem2mem); w `VCODEC_MDP_MTX` dopisz odczyt `R340=%08x` (`readl(rdma0+0x340)`).
  3. Zastąp `M17_*` 5-testową niezależną macierzą `M18_*` w 1 boocie:
     - `M18_RGB565_PRZBYP`: `PRZ0` bypass (`0x8000`), `RGB565` `0xf81f` (izoluje `RDMA0` od `PRZ0`),
     - `M18_RGB565_PRZ_CFG`: `PRZ0=0x01e00e40`, `16x16->16x16`, `RGB565` `0xf81f`,
     - `M18_RGB565_SCALE2X`: `PRZ0=0x01e00e40`, `16x16->32x32`, `ratio=0x0007bdf8`, `RGB565` `0xf81f`,
     - `M18_I420_WHITE`: `PRZ0=0x01e00e40`, `RDMA0 CON=0x8a69f085`, `Y=235/U=128/V=128`,
     - `M18_I420_RED`: `PRZ0=0x01e00e40`, `RDMA0 CON=0x8a69f085`, `Y=81/U=90/V=240`.
- Dług techniczny (Reguła 3): po zaliczeniu `M18_*` zastąpić `udelay(500)` w selfteście pollingiem `ROT_DONE` (`readl_poll_timeout_atomic`), usunąć nieużywane `ioremap` (`brz`/`crz`/`ipp`/`vrz0`/`rot1`/`vrot0`) i przenieść ścieżkę do ioctl `MDP` + kolejki `VDEC`.
- Kryterium sukcesu: `M18_RGB565_PRZ_CFG` daje `OK=1 PIX_NZ=512` i magentę (`P0~f81ff81f`), `M18_RGB565_SCALE2X` daje `OK=1 PIX_NZ=2048 PRZ0=00000000 ROT=00330001/00000000`, `M18_I420_WHITE` biały (`~ffffffff`) i `M18_I420_RED` czerwony (`~f800f800`), bez regresji `V1_VDEC_MFV_ALIVE`, `JPEG_HW`, audio i LCD.
