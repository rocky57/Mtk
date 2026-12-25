# Modul: vcodec
- Etap: Etap 3c-du wdrożony lokalnie (~95% kodu; na PD10 `MTX=1/1/1/0/1/1`, `T6_FHD_1080P_BUF OK=1`) — dodano brakujące rejestry `DATA_UNIT` (`+0x24/+0x28/+0x2c`) i `DU_ROW` (`+0x18/+0x1c/+0x20`) oraz przywrócono start `FILE_ADDR` od `SOI` + `src_size+16` (wg stockowego `jpeg_drv.c:387-452`) + macierz `V1_SOI_DU`, `V2_SOI_RANGE`, `V3_SOI_DU_BRP`, `V4_OVF_IRQ`
- Slowa kluczowe logow: vcodec,VCODEC_DRV,VCODEC_MTX,VCODEC_JPG_MTX,T6_FHD_1080P_BUF,jpg_codec,larb0,irq
- Ostatni dzialajacy punkt: PD10 (`boot-d19cb5a5/vcodec-probe.txt`): `T1_CLK_LARB=1`, `T2_IRQ_CLEAN=1`, `T3_M4U_PT=1`, `T5_VDEC_VENC=1`, `T6_FHD_1080P_BUF=1` (`FRAME_B=3133440 DPB_N=6 DMA=08400000 M4U_MAP=1`), a `V2_SOS_DATA` potwierdził live DMA + IRQ SPI 16 (`IRQS=1, TMO=0`).
- Ostatnia zmiana: dodano `PD10_JPG_DEC_DU_ROW`/`DATA_UNIT`/`IDCT_*` w `pd10-vcodec-m4u.h` i `pd10_jpg_dec_write_du_regs()` w `pd10-vcodec-drv.c` (dla `pd10_vcodec_jpeg_run_hw` i macierzy `V1..V4`).
- Oczekiwane na urzadzeniu: `vcodec-probe.txt` z `V1_SOI_DU` lub `V2_SOI_RANGE` `OK=1` (`INT=0x01`/`0x08`, `IRQS=1`, `TMO=0`) oraz `MTX=1/1/1/1/1/1`.
- Nastepny krok: sprawdzić `boot-*` po wgraniu poprawki `DATA_UNIT`/`RANGE`.
