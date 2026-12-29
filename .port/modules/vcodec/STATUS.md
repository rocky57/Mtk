# Modul: vcodec
- Etap: `boot-3a822702` potwierdził `LARB1=0x801` i `V1_VDEC_MFV_ALIVE OK=1 RST_CLR=1`; wdrożono patch z prawdziwymi bazami MMIO MDP ze stockowego `libmhalmdp.so` (`BRZ=0xc208d000`, `RGB_ROT0=0xc2089000`, `VDO_ROT0=0xc2088000`, `RDMA0=0xc2086000`).
- Slowa kluczowe logow: vcodec,VCODEC_DRV,VCODEC_MTX,VCODEC_JPG_MTX,VCODEC_MDP_MTX,VCODEC_VDEC_MTX,JPEG_HW,FHD_CHECK
- Ostatni dzialajacy punkt: `boot-3a822702/vcodec-probe.txt`: `MTX=1/1/1/1/1/1`, `LARB1=0x801`, `V1_VDEC_MFV_ALIVE OK=1 RST_CLR=1`, `JPEG_HW rc=0`, `FHD_CHECK rc=0`.
- Ostatnia zmiana: poprawiono `PD10_BRZ_BASE` (`0xc208d000`) i `PD10_RGB_ROT0_BASE` (`0xc2089000`), dodano `PD10_RDMA0_BASE`/`PD10_VDO_ROT0_BASE` oraz stockowy reset `BRZ+0x00`/`MMSYS1+0x224` i routing `MOUT+0x158` w `pd10-vcodec-drv.c`.
- Oczekiwane na urzadzeniu: żywe rejestry `BRZ`/`ROT0`/`RDMA0`/`VROT0` w `M1_CLK_ID` oraz `M2_JPG_BRZ_DMA` z `DEC=1`, `PIX_NZ>0` lub aktywnym `BRZ`/`ROT0`.
- Nastepny krok: odczytać `VCODEC_MDP_MTX` z kolejnego boota; po pierwszym `PIX_NZ>0` podpiąć sprzętowy tor MDP YUV->RGB565 i VDEC H.264 pod YouTube.
