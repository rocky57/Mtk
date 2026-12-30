# Modul: vcodec
- Etap: wdrożono krok `M10_*` — fabryczny routing `RDMA0` przez `mm1+0x190 = 0x01/0x02` (bity 3..4 z `RDMA0::_ConfigPre @ 0x1051c..0x10532`) w `pd10-vcodec-drv.c`.
- Slowa kluczowe logow: vcodec,VCODEC_DRV,VCODEC_MTX,VCODEC_JPG_MTX,VCODEC_MDP_MTX,VCODEC_VDEC_MTX,JPEG_HW,FHD_CHECK
- Ostatni dzialajacy punkt: `boot-1b661e37`: `M9_RDIR_*` wszystkie `Q=1/1`, `RPOS=00040000`, `PRZ0=00000002`, `BRZ_WR=96`, `V1_VDEC_MFV_ALIVE OK=1`, `JPEG_HW rc=0`, `FHD_CHECK rc=0`.
- Ostatnia zmiana: dodano pole `m190` w tabeli `cases[]` (`writel(cases[c].m190, mm1 + 0x190U)`) i 9 niezależnych testów `M10_RDIR_190_{1,2}_*` (warianty `PRZ0_ISEL=0/1/2`, `PRZ0` 1:1/bypass, `RGBROT0` DIR/Q=1).
- Oczekiwane na urzadzeniu: `RPOS>00040000`, `IPOS>0`, `ROT_WR>0` oraz pierwsze piksele w RAM (`PIX_NZ>0`, `PIX_CRC!=0`) przy braku regresji audio/LCD.
- Nastepny krok: po wgraniu obrazu odczytać `VCODEC_MDP_MTX` (`M10_*`); po `PIX_NZ>0` przejść z `udelay` na IRQ, ustawić `selftest=0` i ruszyć VDEC H.264.
