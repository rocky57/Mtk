# Plan kroku: vcodec (M8 — HardReset+WarmReset dla czyszczenia kolejki FIFO + 1-word vs 3-word RDMA0 CFG + ślad RQ0..3)
Cel: pierwsze prawdziwe piksele `PIX_NZ>0`, `PIX_CRC!=0`, `ROT_WR>0` przez MT6575 MDP/ROTDMA/LARB1 bez dotykania `LARB3` ani `AUDIO_SRAM`.
Dowód z `boot-69f59e8e` (`M7_*`):
- `LM4U=00000000` (M4U na `LARB1` jest już wyłączone — nie blokuje DMA).
- Sam warm reset (`+0x38=2`) NIE czyści FIFO deskryptorów: `RGBROT0` i `RGBROT1` przyjęły push (`Q=1`, `QSTA=00000010`) wyłącznie w 1. teście, a wszystkie kolejne testy (w tym całe `M7_JPG_BRZ_PRZ0_*`) miały `Q=0` (pełna kolejka po 1. teście).
- `RDMA0` nadal zatrzymał się na `RQ=00000002`, `RPOS=00000000`, `IPOS=00000000` (brak informacji, na którym słowie pusha `+0x58` przeszło z `0x04` na `0x02` i czy RGB565 wymaga 1 słowa `CFG=0x00010080` zamiast 3 słów `0x00070080`).
Zmiany w `current/payload/module/pd10-vcodec-drv.c` (1 boot, `M8_*`):
- Połączyć w `pd10_mdp_reset(base, is_rgbrot)` fabryczny `HardReset` (`+0x38=1 -> 0` do wyczyszczenia FIFO) + `WarmReset` (`+0x38=2`, poll `!=2`, plus errata `+0x368` dla `RGBROT0/1`), aby każdy test miał `Q=1` na `RGBROT0/1`.
- W `pd10_mdp_rdma0_start()` dodać parametr `cfg_val` + `nwords` oraz logowanie `RQ0..RQ3` (stan `rdma0+0x58` przed i po każdym słowie) oraz `PRZ0` status (`prz0+0x08`).
- Macierz `M8_*` (każdy test na czystej kolejce):
  1. `M8_RDMA0_1W_PRZ0_R0` (`CFG=0x00010080`, 1 słowo `src_dma`), `M8_RDMA0_3W_PRZ0_R0` (`CFG=0x00070080`, 3 słowa `src_dma,0,0`), `M8_RDMA0_1W_1TO1` (`PRZ0` active 1:1), `M8_RDMA0_DIR_R0` (direct `CFG=0x00000000`, `ROT CFG=0x00008000` bez bit 7, z czystym `HardReset+WarmReset`).
  2. `M8_JPG_BRZ_PRZ0_B{1,2,4,8}_I1` (z czystym `RGBROT0` `Q=1`!) oraz `M8_JPG_BRZ_PRZ0_B2_I3`, `M8_JPG_BRZ_CRZ_R1_B1`.
- Bezpieczeństwo: wyłącznie dolne 32 KiB MDP SYSRAM (`0xc2000000..0xc2007fff`), 0 zapisów do `LARB3`/`AUDIO_SRAM`/`LARB1+0xf80`, pełny save/restore `MMSYS1`.
Sukces: `Q=1` na każdym teście `RGBROT0/1`, `RDMA0 Q=1/1` oraz `PIX_NZ>0`, `PIX_CRC!=0`, `ROT_WR>0` (lub dokładny ślad `RQ0..RQ3`/`RPOS`/`IPOS`) przy `JPEG_HW rc=0`, `V1_VDEC_MFV_ALIVE OK=1`, `FHD_CHECK rc=0`.
