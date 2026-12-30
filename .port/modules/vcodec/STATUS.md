# Modul: vcodec
- Etap: wdrożono krok `M15_*` — włączenie bloku `MOUT` (`mm1+0x10c=0`, `+0x158=0x2`, `+0x15c=0`, `+0x150=1`) między `R_DMA0_MOUT` a `PRZ0_ISEL` w `pd10-vcodec-drv.c`.
- Slowa kluczowe logow: vcodec,VCODEC_DRV,VCODEC_MTX,VCODEC_JPG_MTX,VCODEC_MDP_MTX,VCODEC_VDEC_MTX,JPEG_HW,FHD_CHECK
- Ostatni dzialajacy punkt: `boot-b35ac74e`: `M14_DIR_RDMA_SROT` zapalił `REQ=00020000/10000040` (`R_DMA0 -> R_DMA0_MOUT -> MOUT_ISEL -> MOUT`).
- Ostatnia zmiana: dodano zapis/odtwarzanie/reset `mm1+0x150` (`MOUT_EN`) oraz 4 niezależne testy `M15_MOUT_{PRZBYP_SROT,PRZ11_SROT,PRZBYP_DROT,RDMA_D2}`.
- Oczekiwane na urzadzeniu: `OK=1`, `PIX_NZ>0`, `PIX_CRC!=0` (lub kolejny wektor `REQ0/REQ1` za `MOUT`/`PRZ0`) bez regresji audio/LCD/JPEG/VDEC.
- Nastepny krok: po wgraniu obrazu odczytać `M15_*` z `vcodec-probe.txt`.
