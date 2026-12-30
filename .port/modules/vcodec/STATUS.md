# Modul: vcodec
- Etap: wdrożono krok `M17_*` — weryfikacja bit-exact `RGB565` (`csc=0`), skalowania `2x` (`16x16->32x32`) i sprzętowej konwersji `I420->RGB565` (`CON=0x8569f085`, `csc=1`) z logowaniem `P0=%08x`.
- Slowa kluczowe logow: vcodec,VCODEC_DRV,VCODEC_MTX,VCODEC_JPG_MTX,VCODEC_MDP_MTX,VCODEC_VDEC_MTX,JPEG_HW,FHD_CHECK
- Ostatni dzialajacy punkt: `boot-21b43976`: `M16_PRZ_MOUT2_RGB0_D OK=1 PIX_NZ=512` (pierwsze realne piksele MDP w DRAM, `RDMA0_DONE=1`, `ROT_DONE=1`, `REQ=0/0`, `LARB1=0`).
- Ostatnia zmiana: dodano `csc_en`, `out_w/out_h`, `u_dma/v_dma`, `src_stride`, `P0` oraz 4 testy `M17_{RGB565_EXACT,RGB565_SCALE2X,I420_WHITE,I420_RED}` w `pd10-vcodec-drv.c`.
- Oczekiwane na urzadzeniu: 4× `OK=1`, `P0=f81ff81f` (`PIX_CRC=3e310000`), `PIX_NZ=2048` na `SCALE2X`, biały (`~ffffffff`) i czerwony (`~f800f800`) z `I420` bez regresji audio/LCD/JPEG/VDEC.
- Nastepny krok: po potwierdzeniu `M17_*` wystawić ioctl `MDP` w `/dev/pd10-vcodec` i przejść do sprzętowego dekodowania `VDEC`.
