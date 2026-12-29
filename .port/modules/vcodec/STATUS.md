# Modul: vcodec
- Etap: `boot-2594decc` ożywił **`BRZ (0xc208d000)`** (`BRZ=00000001/00000005`, `MOUT +0x158=1/+0x220=1`, `V1_VDEC_MFV_ALIVE OK=1 RST_CLR=1`); wdrożono patch ze stockowymi offsetami `RGB_ROT0` (`STOP=+0x28`, `EN=+0x30`, `RESET=+0x38`, `+0x330..+0x348`).
- Slowa kluczowe logow: vcodec,VCODEC_DRV,VCODEC_MTX,VCODEC_JPG_MTX,VCODEC_MDP_MTX,VCODEC_VDEC_MTX,JPEG_HW,FHD_CHECK
- Ostatni dzialajacy punkt: `boot-2594decc/vcodec-probe.txt`: `BRZ=00000001/00000005`, `LARB1=0x801`, `V1_VDEC_MFV_ALIVE OK=1 RST_CLR=1`, `JPEG_HW rc=0`, `FHD_CHECK rc=0`.
- Ostatnia zmiana: przełączono `RGB_ROT0`/`VDO_ROT0`/`RDMA0` w `pd10_vcodec_selftest_mdp_brz()` na stockowe offsety z `libmhalmdp.so` (`+0x28` STOP, `+0x30` EN, `+0x38` RESET, `+0x330` SRC_W_H, `+0x338` CLIP_OFS, `+0x340` CLIP_W_H, `+0x348` DST_W_IN_BYTE).
- Oczekiwane na urzadzeniu: żywe `ROT0` (`+0x30=1`, `+0x318=dst_dma`) w `M2_JPG_BRZ_DMA` oraz pierwsze piksele w RAM (`DEC=1`, `PIX_NZ>0`).
- Nastepny krok: odczytać `VCODEC_MDP_MTX` z kolejnego boota; po `PIX_NZ>0` podpiąć sprzętowy tor MDP YUV->RGB565 i VDEC H.264 pod YouTube.
