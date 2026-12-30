# Modul: vcodec
- Etap: wdrożono krok `M12_*` — zrzut `LARB1`/`RDMA0` (`M12_LARB1_DUMP`), offset względny SYSRAM (`0x00001000`), pełny skan 32 KiB SYSRAM (`SYS_WR`), `CFG=0x8000`, `FIFO_CFG (+0x36c/+0x370)` i tryb deskryptorowy `RDMA0` (`M12_RDMA_DESC1`).
- Slowa kluczowe logow: vcodec,VCODEC_DRV,VCODEC_MTX,VCODEC_JPG_MTX,VCODEC_MDP_MTX,VCODEC_VDEC_MTX,JPEG_HW,FHD_CHECK
- Ostatni dzialajacy punkt: `boot-5222b694`: `M11_*` dały `RD_W=deadbeef/deadbeef` przy `RPOS=00040000`, `Q=1/1`; `V1_VDEC_MFV_ALIVE OK=1`, `JPEG_HW rc=0`, `FHD_CHECK rc=0`.
- Ostatnia zmiana: dodano `M12_LARB1_DUMP` i 4 niezależne testy `M12_RDMA_{SYSRAM_REL,CFG8000,FIFO_CFG,DESC1}` ze skanem całych dolnych 32 KiB SYSRAM (`SYS_WR`) w `pd10-vcodec-drv.c`.
- Oczekiwane na urzadzeniu: diagnoza `LARB1` M4U/fault oraz `SYS_WR>0` / `RD_W=f81ff81f` / `IPOS>0` / `PIX_NZ>0` bez regresji audio/LCD/JPEG/VDEC.
- Nastepny krok: po wgraniu obrazu odczytać `M12_*` z `vcodec-probe.txt`.
