# Modul: vcodec
- Etap: wdrożono krok `M11_*` — odczyt SYSRAM `RDMA0` (`RD_W` z `0xc2001000/+0x1004`), ścieżka alternatywna `RDMA0 -> CRZ/IPP/VRZ0 -> RGBROT1` oraz warianty `RDMA0 CON` (`0x80000082`/`0x00000082`) w `pd10-vcodec-drv.c`.
- Slowa kluczowe logow: vcodec,VCODEC_DRV,VCODEC_MTX,VCODEC_JPG_MTX,VCODEC_MDP_MTX,VCODEC_VDEC_MTX,JPEG_HW,FHD_CHECK
- Ostatni dzialajacy punkt: `boot-a62511bf`: `M10_*` wszystkie `Q=1/1`, `RPOS=00040000`, `PRZ0=00000002`, `V1_VDEC_MFV_ALIVE OK=1`, `JPEG_HW rc=0`, `FHD_CHECK rc=0`.
- Ostatnia zmiana: wyczyszczono `sysram+0x1000` przed każdym testem i dodano log `RD_W=%08x/%08x` + 6 niezależnych testów `M11_RDIR_CRZ_R1_M{1,2,4}`, `M11_RDIR_PRZ0_R0_C{0,1}`, `M11_RDIR_M07_I0`.
- Oczekiwane na urzadzeniu: `RD_W=f81ff81f` (potwierdzenie realnego odczytu `RDMA0` z RAM) oraz `IPOS>0`, `ROT_WR>0`, `PIX_NZ>0` bez regresji audio/LCD.
- Nastepny krok: po wgraniu obrazu odczytać `VCODEC_MDP_MTX` (`M11_*`) z `vcodec-probe.txt`.
