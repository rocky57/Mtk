# Plan kroku: vcodec (M7 — stock warm reset +0x38=2, RGBROT errata +0x368, RDMA0 +0x20/+0x78, telemetria POS/LARB1)
Cel: pierwsze prawdziwe piksele `PIX_NZ>0`, `PIX_CRC!=0`, `ROT_WR>0` przez MT6575 MDP/ROTDMA/LARB1 bez dotykania `LARB3` ani `AUDIO_SRAM`.
Dowód z `boot-3cbff235` (`M6_*`):
- `RGBROT0/1` zaakceptowały push deskryptora (`Q=1`, `QSTA=00000010` vs `00000004` w `DIR`), `JPG_DEC->BRZ` zdekodował 16x16 YUV420 (`BRZ_WR=96`, `BRZ_W=80808080`), ale `RDMA0` odrzucił push (`Q=0/1`, `RQ=00000002`) i `ROT_WR=0`, `PIX_NZ=0`.
Root cause z `libmhalmdp.so`:
- `RDMA_I::Reset @ 0x14168` i `ROTDMA_I::Reset @ 0x12548..0x125ea`: stock używa warm reset `+0x38=2` (poll `!=2`, bez zostawiania `STOP=1` w `+0x28`), a dla `RGBROT0/1` wykonuje sekwencję erraty na `+0x368` (`0x08000003`, 5x `+0x38=2`, `0x08000007`, `+0x38=2`).
- `RDMA_I::_Config @ 0x17c40..0x17c98`: przed push do `+0x70` zapisuje `CFG=0` -> `CFG=0x00070080`, `+0x20=0`, `+0x78=1` (RGB) / `0` (YUV) i dopiero po `+0x340/+0x344/+0x348` wrzuca 3 słowa do `+0x70`.
- Brakowało telemetrii przepływu pikseli (`rdma0+0x3c8` `OUT_POS`, `rot+0x430` `IN_POS`, `+0x40/+0x48` queue state, `LARB1+0xf80` `M4U_EN`).
Zmiany w `current/payload/module/pd10-vcodec-drv.c` (1 boot, `M7_*`):
- Zaimplementować `pd10_mdp_warm_reset(base, is_rgbrot)` (z erratą `+0x368` dla `RGBROT0/1`, bez `STOP=1` podczas konfiguracji) oraz poprawić kolejność w `pd10_mdp_rdma0_start()` (`CFG=0 -> 0x00070080`, `+0x20=0`, `+0x78=1/0`, push 3 słów).
- Dodać logowanie telemetrii w każdym teście `M7_*`: `RPOS` (`rdma0+0x3c8`), `IPOS` (`rot+0x430`), `Q40` (`+0x40`), `Q48` (`+0x48`), `QSTA` (`+0x58`), `LM4U` (`LARB1+0xf80` read-only).
- Macierz `M7_*`:
  1. `M7_RDMA0_PRZ0_R0` (warm reset + `+0x20=0` + `+0x78=1`, `PRZ0` bypass `0x8000`), `M7_RDMA0_PRZ0_1TO1` (`PRZ0` active 1:1), `M7_RDMA0_PRZ0_78Z` (`+0x78=0`).
  2. `M7_JPG_BRZ_PRZ0_B1/B2/B4/B8_I1` (warm reset + errata `+0x368`, `RGBROT0`) oraz `M7_JPG_BRZ_CRZ_R1_B1/B2` (`RGBROT1`).
- Bezpieczeństwo: wyłącznie dolne 32 KiB MDP SYSRAM (`0xc2000000..0xc2007fff`), 0 zapisów do `LARB3`/`AUDIO_SRAM`/`LARB1+0xf80`, pełny save/restore `MMSYS1`.
Sukces: `RDMA0 Q=1/1` oraz `PIX_NZ>0`, `PIX_CRC!=0`, `ROT_WR>0` (albo jednoznaczne `RPOS`/`IPOS`/`LM4U` wskazujące ostatnią bramkę) przy `JPEG_HW rc=0`, `V1_VDEC_MFV_ALIVE OK=1`, `FHD_CHECK rc=0`.
