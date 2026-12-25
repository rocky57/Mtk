# Modul: vcodec
- Etap: Etap 3c-sos wdrożony lokalnie (~92% kodu; na PD10 `MTX=1/1/1/0/1/1`, `T6_FHD_1080P_BUF OK=1`) — `pd10_vcodec_jpeg_run_hw()` startuje od danych `SOS` (`V2_SOS_DATA`: `IRQS=1, TMO=0`)
- Slowa kluczowe logow: vcodec,VCODEC_DRV,VCODEC_MTX,VCODEC_JPG_MTX,T6_FHD_1080P_BUF,jpg_codec,larb0,irq
- Ostatni dzialajacy punkt: PD10 (`boot-b913cb8d/vcodec-probe.txt`): `T1_CLK_LARB=1`, `T2_IRQ_CLEAN=1`, `T3_M4U_PT=1`, `T5_VDEC_VENC=1`, `T6_FHD_1080P_BUF=1` (`FRAME_B=3133440 DPB_N=6 DMA=08800000 M4U_MAP=1`); `V2_SOS_DATA` potwierdził `IRQS=1, TMO=0, INT=00000004`.
- Ostatnia zmiana: przełączono `pd10_vcodec_jpeg_run_hw()` w `pd10-vcodec-drv.c` na offset `SOS` (`pd10_jpeg_find_sos_data()`).
- Oczekiwane na urzadzeniu: `pd10_vcodec_jpeg_run_hw()` nie zawiesza się na `STA=8ee11002` i zwraca IRQ (`TMO=0`).
- Nastepny krok: wypełnić 2 KiB tablicę `TBLS_ADDR` (`DQT`/`DHT`) przed triggerem, aby uzyskać `INT=00000001` (`EOF`) w `T4_JPEG_HW_DEC`.
