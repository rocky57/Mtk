# Plan kroku: vcodec (M5 — stock bypass/MOUT/ROTDMA/RDMA0 fix + 1-boot macierz)
Cel: pierwsze prawdziwe piksele `PIX_NZ>0`, `PIX_CRC!=0` przez MT6575 MDP/ROTDMA/LARB1 bez dotykania `LARB3` ani `AUDIO_SRAM`.
Dowód z `boot-6fb7a36c`: `M4_SYSRAM_RW OK=1`, `BRZ_WR=96` (384 B = 16x16 YUV420 z `JPG_DEC` zapisane!), ale `ROT_WR=0` i `PIX_NZ=0` na wszystkich 6 ścieżkach.
4 przyczyny z `libmhalmdp.so`:
1. `RESZ_I/VRZ_I::_Enable`: bypass resizera to bit 15 (`0x8000` w `+0x00`), a nie `0x1000` (przy `0x1000` i `+0x04=0` `CRZ`/`PRZ0`/`VRZ0` stoją).
2. `MOUT_SEL` (`mm1+0x138/+0x168/+0x228`): multi-bit `0x07`/`0x0f` powoduje deadlock na nieaktywnych sinkach; brak też impulsu `MOUT_CLR` (`1->0` w `+0x134/+0x164/+0x224`).
3. `ROTDMA_I::_Config`: `rot+0x36c` wymaga `(bpp*buf_lines)<<8` (`0x0110200f` dla 16 linii RGB565, zamiast `0x0101000f`), plus `rot+0x370=0x00020011`, `rot+0x374=0x00020011`, `rot+0x380=rot+0x388=base+0x200`.
4. `RDMA_I::_Config`: brak rejestrów SYSRAM `rdma0+0x384=0xc2001000` i `rdma0+0x388=0x1000`.
Zmiany w `current/payload/module/pd10-vcodec-drv.c` (1 boot, `M5_*`):
- Naprawić `pd10_mdp_rotdma_start()` (`+0x36c=0x0110200f`, `+0x370=+0x374=0x00020011`, `+0x380=+0x388=sram+0x200`) i `pd10_mdp_rdma0_start()` (`+0x384=0xc2001000`, `+0x388=0x1000`, `MOUT_CLR` 1->0).
- Naprawić bypass `CRZ`/`PRZ0`/`VRZ0` na `+0x00=0x8000` (`+0x04=0`) i dodać impuls `MOUT_CLR` (`+0x164`/`+0x224` `1->0`) oraz jedno-bitowy `MOUT_SEL`.
- `M5_RDMA0_PRZ0_R0`: dokładna ścieżka stock (`MdpPathDisplayFromMemory`): `RDMA0_MOUT_SEL=0x04`, `PRZ0_ISEL=0`, `PRZ0_MOUT_SEL=0x01`, `RGBROT0_ISEL=0`, `PRZ0=0x8000` -> 16x16 RGB565 do DRAM.
- `M5_RDMA0_PRZ0_1TO1`: jak wyżej, ale `PRZ0` w trybie aktywnym 1:1 (`+0x00=0x3000`, `+0x10/+0x14/+0xf0=0x00100010`, `+0x18/+0x1c=0x00100000`, `+0x40=0x0101`, `+0x04=1`) na wypadek gdyby `PRZ0` nie akceptował bypass.
- `M5_JPG_BRZ_PRZ0_R0`: `JPG_DEC -> BRZ -> PRZ0(0x8000) -> RGBROT0` z pojedynczym bitem `BRZ_MOUT_SEL` (`0x01/0x02/0x04/0x08` + `PRZ0_ISEL=1..3` w mini-macierzy) + dump 4 słów `BRZ SYSRAM` (`0xc2000000`).
- `M5_JPG_BRZ_CRZ_R1`: `JPG_DEC -> BRZ -> CRZ(0x8000) -> IPP(0x1000) -> VRZ0(0x8000) -> RGBROT1` z jedno-bitowym `BRZ_MOUT_SEL` i `CRZ_ISEL=1`.
- Bezpieczeństwo: wyłącznie dolne 32 KiB MDP SYSRAM (`0xc2000000..0xc2007fff`), 0 zapisów do `LARB3`/`AUDIO_SRAM`, pełny save/restore `MMSYS1` i reset silników.
Sukces: `PIX_NZ>0` i `PIX_CRC!=0` (lub `ROT_WR>0`) w min. 1 teście `M5_*`, przy `JPEG_HW rc=0`, `V1_VDEC_MFV_ALIVE OK=1`, `FHD_CHECK rc=0` i braku regresji audio/LCD.
