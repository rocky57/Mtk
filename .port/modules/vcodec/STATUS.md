# Modul: vcodec
- Etap: wdrożono krok `M6_*` — push deskryptorów do FIFO `+0x70` (`QUEUE_DATA`, poll `+0x58 & 1`) dla `RDMA0` i `RGBROT0/1` z `libmhalmdp.so` + wariant porównawczy `direct_mode` w `pd10-vcodec-drv.c`.
- Slowa kluczowe logow: vcodec,VCODEC_DRV,VCODEC_MTX,VCODEC_JPG_MTX,VCODEC_MDP_MTX,VCODEC_VDEC_MTX,JPEG_HW,FHD_CHECK
- Ostatni dzialajacy punkt: `boot-94116f37`: `M1_CLK_ID OK=1`, `M4_SYSRAM_RW OK=1`, **`BRZ_WR=96` i `BRZ_W=80808080`** (100% prawdziwy 16x16 szary YUV420 z `JPG_DEC`), `V1_VDEC_MFV_ALIVE OK=1`, `JPEG_HW rc=0`, `FHD_CHECK rc=0`.
- Ostatnia zmiana: dodano `pd10_mdp_queue_push()` (poll `+0x58 & 1`, zapis `+0x70`) przed `EN=1` — 1× (`dst_dma`) w `pd10_mdp_rotdma_start()`, 3× (`src_dma`, `0`, `0`) w `pd10_mdp_rdma0_start()` — oraz wariant `M6_RDMA0_PRZ0_DIR` (bez bitu 7 `CFG`) i zwartą macierz `M6_*` z logowaniem `Q`/`RQ`/`QSTA`.
- Oczekiwane na urzadzeniu: pierwsze prawdziwe piksele `PIX_NZ>0`, `PIX_CRC!=0` oraz `ROT_WR>0` na `M6_RDMA0_PRZ0_*` i/lub `M6_JPG_BRZ_*` bez regresji audio/LCD (`LARB3`/`AUDIO_SRAM` nietknięte).
- Nastepny krok: zbudować obraz w CI, wgrać na PD10 i odczytać `VCODEC_MDP_MTX` (`M6_*`) z `vcodec-probe.txt`.
