# Modul: vcodec
- Etap: wdrożono krok `M13_*` — fabryczna sekwencja `RDMA_I::_Config` (`CFG=0x00070080`, 3 słowa `src_dma,0,0`, `+0x28=0`) i `ROTDMA_I::_Config` (`CFG=0x03f28080`/`0x00f28080`, `+0x200=7`) z `libmhalmdp.so` + log `REQ0/REQ1` (`mm1+0x200/+0x204`).
- Slowa kluczowe logow: vcodec,VCODEC_DRV,VCODEC_MTX,VCODEC_JPG_MTX,VCODEC_MDP_MTX,VCODEC_VDEC_MTX,JPEG_HW,FHD_CHECK
- Ostatni dzialajacy punkt: `boot-74ea6565`: `LARB1` M4U=0 (czyste PA, 0 faultów), `V1_VDEC_MFV_ALIVE OK=1`, `JPEG_HW rc=0`, `FHD_CHECK rc=0`.
- Ostatnia zmiana: zastąpiono `M12_*` 4 niezależnymi testami `M13_STOCK_{PRZ11,Q78_1,PRZBYP,SYSR_0F}` w `pd10-vcodec-drv.c`.
- Oczekiwane na urzadzeniu: `PIX_NZ>0` / `ROT_WR>0` / `IPOS>0` oraz odczyt `REQ=mm1+0x200/0x204` bez regresji audio/LCD/JPEG/VDEC.
- Nastepny krok: po wgraniu obrazu odczytać `M13_*` z `vcodec-probe.txt`.
