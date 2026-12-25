# Modul: vcodec
- Etap: Etap 3c-skip wdrożony lokalnie (~95% kodu; na PD10 `MTX=1/1/1/0/1/1`, `T6_FHD_1080P_BUF OK=1`) — test ominięcia wyjściowego FIFO `BRZ/MDP` w `JPG_CODEC` (`V2_SOI_ROW1` z `IDCT_START=1/END=1` oraz `V3_SOI_SKIP` z `IDCT_SKIP1/2=0xffffffff`)
- Slowa kluczowe logow: vcodec,VCODEC_DRV,VCODEC_MTX,VCODEC_JPG_MTX,T6_FHD_1080P_BUF,jpg_codec,larb0,irq
- Ostatni dzialajacy punkt: PD10 (`boot-6ac197e7/vcodec-probe.txt`): `T1_CLK_LARB=1`, `T2_IRQ_CLEAN=1`, `T3_M4U_PT=1`, `T5_VDEC_VENC=1`, `T6_FHD_1080P_BUF=1`, `V4_OVF_IRQ` (`INT=0x04, IRQS=1, TMO=0`); `V1_SOI_DU` i `V2_SOI_RANGE` (`START=0/END=0`) zatrzymały się na `STA=8ee11002`.
- Ostatnia zmiana: dodano `PD10_JPG_DEC_IDCT_SKIP1/2` w `pd10-vcodec-m4u.h` oraz warianty `V2_SOI_ROW1` i `V3_SOI_SKIP` w `pd10-vcodec-drv.c`.
- Oczekiwane na urzadzeniu: `vcodec-probe.txt` z `V2_SOI_ROW1` lub `V3_SOI_SKIP` `OK=1` (`INT=0x01`/`0x08`, `IRQS=1`, `TMO=0`) i `MTX=1/1/1/1/1/1`.
- Nastepny krok: odczytać wynik `V2_SOI_ROW1`/`V3_SOI_SKIP` z kolejnego `boot-*`.
