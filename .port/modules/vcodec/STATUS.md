# Modul: vcodec
- Etap: wdrożono krok `M9_*` — macierz 10 niezależnych testów na bazie działającego `RDMA0(DIR)` (`RPOS=00040000`) + `PRZ0(1:1 / BYP+EN=1)` + `RGBROT0(DIR / Q=1)` + sweep `RDMA0_MOUT_SEL`/`RGBROT0_ISEL` + `JPG->BRZ->PRZ0(1:1)->RGBROT0(DIR)` w `pd10-vcodec-drv.c`.
- Slowa kluczowe logow: vcodec,VCODEC_DRV,VCODEC_MTX,VCODEC_JPG_MTX,VCODEC_MDP_MTX,VCODEC_VDEC_MTX,JPEG_HW,FHD_CHECK
- Ostatni dzialajacy punkt: `boot-09603650`: `HardReset+WarmReset` dał `Q=1` na każdym teście, **`M8_RDMA0_DIR_R0` wczytał 4 linie z RAM (`RPOS=00040000`)**, `BRZ_WR=96`, `V1_VDEC_MFV_ALIVE OK=1`, `JPEG_HW rc=0`, `FHD_CHECK rc=0`.
- Ostatnia zmiana: zastąpiono macierz `M8_*` macierzą `M9_*` parującą `RDMA0(DIR)` z aktywnym `PRZ0(1:1, EN=1)`, `PRZ0(0x8000, EN=1/0)`, `RGBROT0(DIR/Q=1)`, sweepem `RDMA0_MOUT_SEL`/`RGBROT0_ISEL` oraz `M9_JPG_BRZ_1TO1_R0DIR`.
- Oczekiwane na urzadzeniu: `RPOS>00040000`, `IPOS>0`, `ROT_WR>0` oraz pierwsze piksele w RAM (`PIX_NZ>0`, `PIX_CRC!=0`) przy `JPEG_HW rc=0`, `V1_VDEC_MFV_ALIVE OK=1`, `FHD_CHECK rc=0` i braku regresji audio/LCD.
- Nastepny krok: po wgraniu obrazu odczytać `VCODEC_MDP_MTX` (`M9_*`) z `vcodec-probe.txt`; po `PIX_NZ>0` zamienić `udelay` na IRQ, ustawić `selftest=0` i ruszyć VDEC H.264.
