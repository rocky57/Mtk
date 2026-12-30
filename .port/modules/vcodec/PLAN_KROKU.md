# Plan kroku: vcodec (M10 — fabryczne RDMA0_MOUT2 w mm1+0x190 = 0x01/0x02 z libmhalmdp.so)
Cel: odblokować przepływ pikseli z `RDMA0` (`RPOS=00040000`) przez `PRZ0` do `RGBROT0` w RAM (`RPOS>00040000`, `IPOS>0`, `ROT_WR>0`, `PIX_NZ>0`, `PIX_CRC!=0`) bez dotykania `LARB3`/`AUDIO_SRAM`.
Dowód z `boot-1b661e37` (`M9_*`) i `libmhalmdp.so`:
- W każdym `M9_RDIR_*` `RDMA0` napełnił swój 4-liniowy bufor (`RPOS=00040000`), `PRZ0=00000002`, ale `IPOS=00000000` niezależnie od `mm1+0x138` (`0x01`/`0x02`/`0x04`).
- Disassembly `RDMA0::_ConfigPre @ 0x1051c..0x10532` wyjaśnia przyczynę: `mm1+0x138` to bity `0..2` routingu `RDMA0`, a **`mm1+0x190` to bity `3..4` routingu `RDMA0` (`0x01` / `0x02`)** — my zawsze wpisywaliśmy `0` do `mm1+0x190`, więc żaden piksel nie był kierowany do `PRZ0`!
Zmiany w `current/payload/module/pd10-vcodec-drv.c` (1 boot, `M10_*`):
- Dodać parametr `m190` w tabeli `cases[]` (`writel(cases[c].m190, mm1 + 0x190U)`) i przetestować w 1 boocie zwartą macierz 9 niezależnych przypadków:
  1. `M10_RDIR_190_1_I0_1TO1`, `M10_RDIR_190_1_I0_BYP` (`mm1+0x138=0`, `mm1+0x190=1`, `PRZ0_ISEL=0`, `PRZ0` 1:1 / bypass, `RGBROT0` DIR)
  2. `M10_RDIR_190_2_I0_1TO1`, `M10_RDIR_190_2_I0_BYP` (`mm1+0x138=0`, `mm1+0x190=2`, `PRZ0_ISEL=0`, `PRZ0` 1:1 / bypass, `RGBROT0` DIR)
  3. `M10_RDIR_190_1_I1`, `M10_RDIR_190_1_I2`, `M10_RDIR_190_2_I1`, `M10_RDIR_190_2_I2` (`PRZ0_ISEL=1/2` z `PRZ0` 1:1)
  4. `M10_RDIR_190_1_R0Q` (`mm1+0x190=1`, `PRZ0` 1:1, `RGBROT0` Q=1)
- Audyt długu: po `PIX_NZ>0` w kolejnym kroku zastąpić `udelay` sprzętowym IRQ i ustawić `selftest=0`.
- Bezpieczeństwo: wyłącznie dolne 32 KiB MDP SYSRAM (`0xc2000000..0xc2007fff`), 0 zapisów do `LARB3`/`AUDIO_SRAM`, pełny save/restore `MMSYS1`.
Sukces: `RPOS>00040000`, `IPOS>0`, `ROT_WR>0`, `PIX_NZ>0`, `PIX_CRC!=0` przy `JPEG_HW rc=0`, `V1_VDEC_MFV_ALIVE OK=1`, `FHD_CHECK rc=0`.
