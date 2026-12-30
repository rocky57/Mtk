# Modul: vcodec
- Etap: wdrożono krok `M16_*` — dobór właściwego bitu `PRZ0_MOUT_SEL` (`0x02`/`0x04` dla `RGB_ROT0`, `0x01` dla `VDO_ROT0`) na działającym już froncie `RDMA0 direct -> MOUT -> PRZ0 1:1`.
- Slowa kluczowe logow: vcodec,VCODEC_DRV,VCODEC_MTX,VCODEC_JPG_MTX,VCODEC_MDP_MTX,VCODEC_VDEC_MTX,JPEG_HW,FHD_CHECK
- Ostatni dzialajacy punkt: `boot-2b3d49c8`: `M15_MOUT_PRZ11_SROT` zakończył pełny odczyt `RDMA0` (`IRQ_DONE=1`, `EN=0`) i przesłał piksele aż do `PRZ0_MOUT -> VDO_ROT0_ISEL -> VDO_ROT0` (`REQ=00000100/00000024`).
- Ostatnia zmiana: dodano `prz_mout`, `use_vrot0` i 4 niezależne testy `M16_PRZ_MOUT{2_RGB0,4_RGB0,1_VDO0,2_RGB0_D}` w `pd10-vcodec-drv.c`.
- Oczekiwane na urzadzeniu: `OK=1`, `PIX_NZ>0`, `PIX_CRC!=0` (pierwsze realne piksele MDP w DRAM) bez regresji audio/LCD/JPEG/VDEC.
- Nastepny krok: po wgraniu obrazu odczytać `M16_*` z `vcodec-probe.txt`.
