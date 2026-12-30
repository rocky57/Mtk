# Plan kroku: vcodec (M6 — RDMA0/ROTDMA descriptor queue push +0x70/+0x58)
Cel: pierwsze prawdziwe piksele `PIX_NZ>0`, `PIX_CRC!=0` przez MT6575 MDP/ROTDMA/LARB1 bez dotykania `LARB3` ani `AUDIO_SRAM`.
Dowód z `boot-94116f37`: `BRZ_WR=96` i `BRZ_W=80808080` (100% prawdziwy 16x16 szary YUV420 z `JPG_DEC`), ale `RDMA0=00230000/00000001` i `ROT=00330000/00000001/00000000` (`ROT_WR=0`, `PIX_NZ=0`).
Root cause z `libmhalmdp.so` (`RDMA_I::_Config @ 0x17c82..0x17d5c` i `ROTDMA_I::_DescQueueRefillByIndex @ 0x11c88..0x11d6a`):
- `CFG` (`+0x18`) ma ustawiony bit 7 (`0x80` = `DESC_MODE`: `0x00070080` w `RDMA0`, `0x00028080` w `RGBROT0/1`).
- W `DESC_MODE` silniki NIE startują przy `EN=1`, dopóki nie wrzucimy deskryptorów do FIFO `+0x70` (`QUEUE_DATA`, po odpytaniu `+0x58 & 1` `QUEUE_WSTA`):
  * `RDMA0`: 3 słowa do `rdma0 + 0x70` (`src_dma`, `0`, `0`).
  * `RGBROT0`/`RGBROT1`: 1 słowo do `rot + 0x70` (`dst_dma`).
Zmiany w `current/payload/module/pd10-vcodec-drv.c` (1 boot, `M6_*`):
- Dodać helper `pd10_mdp_queue_push(base, val)` (poll `+0x58 & 1`, zapis do `+0x70`) i wywołać go przed `EN=1`: 1x (`dst_dma`) w `pd10_mdp_rotdma_start()`, 3x (`src_dma`, `0`, `0`) w `pd10_mdp_rdma0_start()`.
- Dodać wariant `direct_mode` (bit 7 `CFG` wyzerowany: `0x00000000` / `0x00008000` bez push `+0x70`) dla testu porównawczego.
- Macierz `M6_*` (z logowaniem `QSTA=+0x58/+0x5c`, zwarta liczba testów mieszcząca się w `vcodec-probe.txt`):
  1. `M6_RDMA0_PRZ0_R0` (stock queue mode: `RDMA0 -> PRZ0(0x8000) -> RGBROT0`), `M6_RDMA0_PRZ0_1TO1` (active 1:1 `PRZ0`), `M6_RDMA0_PRZ0_DIR` (direct-reg mode bez bit 7).
  2. `M6_JPG_BRZ_PRZ0_B1/B2/B4/B8_I1/I3` (queue mode `RGBROT0`, pojedynczy bit `BRZ_MOUT_SEL`) oraz `M6_JPG_BRZ_CRZ_R1_B1/B2` (queue mode `RGBROT1`).
- Bezpieczeństwo: wyłącznie dolne 32 KiB MDP SYSRAM (`0xc2000000..0xc2007fff`), 0 zapisów do `LARB3`/`AUDIO_SRAM`, pełny save/restore `MMSYS1` i reset silników.
Sukces: `PIX_NZ>0` i `PIX_CRC!=0` (oraz `ROT_WR>0`) w `M6_RDMA0_*` i/lub `M6_JPG_BRZ_*`, przy `JPEG_HW rc=0`, `V1_VDEC_MFV_ALIVE OK=1`, `FHD_CHECK rc=0` i braku regresji audio/LCD.
