# Plan kroku: vcodec (M11 — odczyt SYSRAM RDMA0 + ścieżki alternatywne CRZ/RGBROT1 i VDO_ROT0)
Cel: ustalić, czy `RDMA0` realnie wczytuje `0xf81f` do SYSRAM (`0xc2001000`), i przepchnąć piksele alternatywną ścieżką bez `PRZ0` (`CRZ->IPP->VRZ0->RGBROT1` lub `VDO_ROT0`) do RAM (`PIX_NZ>0`, `ROT_WR>0`).
Dowód z `boot-a62511bf` (`M10_*`):
- Wszystkie warianty `M10_RDIR_190_{1,2}_*` zatrzymały się dokładnie na `RPOS=00040000`, `IPOS=00000000`, `PRZ0=00000002` — czyli `RDMA0` zatrzymuje się na 4 liniach niezależnie od `mm1+0x190`.
- Nie sprawdziliśmy jeszcze zawartości `RDMA0` SYSRAM (`0xc2001000`) ani ścieżki `RDMA0(DIR)` z pominięciem `PRZ0` (`CRZ->IPP->VRZ0->RGBROT1`) ani bezpośredniego `VDO_ROT0` (`PRZ0_MOUT_SEL=0x02`).
Zmiany w `current/payload/module/pd10-vcodec-drv.c` (1 boot, `M11_*`):
- Wyczyścić przed każdym testem 64 B w `sysram+0x1000` (`0xdeadbeef`) i logować `RD_W=%08x/%08x` (`sysram+0x1000/+0x1004`) — natychmiastowy dowód, czy `RDMA0` wczytał `f81ff81f` z RAM.
- Zwarty zestaw 6 niezależnych testów `M11_*`:
  1. `M11_RDIR_CRZ_R1_M1` (`mm1+0x138=0x01`, `CRZ_ISEL=0`, `CRZ/IPP/VRZ0` bypass -> `RGBROT1` DIR)
  2. `M11_RDIR_CRZ_R1_M2` (`mm1+0x138=0x02`, `CRZ_ISEL=0`, `CRZ/IPP/VRZ0` bypass -> `RGBROT1` DIR)
  3. `M11_RDIR_CRZ_R1_M4` (`mm1+0x138=0x04`, `CRZ_ISEL=1`, `CRZ/IPP/VRZ0` bypass -> `RGBROT1` DIR)
  4. `M11_RDIR_PRZ0_R0_C0` (`RDMA0 CON=0x80000082`, `mm1+0x138=0x04`, `PRZ0` 1:1 -> `RGBROT0` DIR)
  5. `M11_RDIR_PRZ0_R0_C1` (`RDMA0 CON=0x00000082`, `mm1+0x138=0x04`, `PRZ0` 1:1 -> `RGBROT0` DIR)
  6. `M11_RDIR_M07_I0` (`mm1+0x138=0x04`, `mm1+0x190=0x01`, `PRZ0` bypass -> `RGBROT0` DIR)
- Bezpieczeństwo: wyłącznie dolne 32 KiB MDP SYSRAM (`0xc2000000..0xc2007fff`), 0 zapisów do `LARB3`/`AUDIO_SRAM`, pełny save/restore `MMSYS1`.
Sukces: `RD_W=f81ff81f` oraz `IPOS>0`, `ROT_WR>0`, `PIX_NZ>0` przy `JPEG_HW rc=0`, `V1_VDEC_MFV_ALIVE OK=1`, `FHD_CHECK rc=0`.
