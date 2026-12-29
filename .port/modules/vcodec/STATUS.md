# Modul: vcodec
- Etap: wdrożono poprawki `M5_*` z `libmhalmdp.so` (ROTDMA FIFO/SYSRAM, RDMA0 SYSRAM, bypass `0x8000`, jedno-bitowe `MOUT_SEL`) oraz niezależną macierz 1-boot w `pd10-vcodec-drv.c`.
- Slowa kluczowe logow: vcodec,VCODEC_DRV,VCODEC_MTX,VCODEC_JPG_MTX,VCODEC_MDP_MTX,VCODEC_VDEC_MTX,JPEG_HW,FHD_CHECK
- Ostatni dzialajacy punkt: `boot-6fb7a36c/vcodec-probe.txt`: `M1_CLK_ID OK=1`, `M4_SYSRAM_RW OK=1`, **`BRZ_WR=96`** (384 B = 16x16 YUV420 z `JPG_DEC` w MDP SYSRAM), `V1_VDEC_MFV_ALIVE OK=1`, `JPEG_HW rc=0`, `FHD_CHECK rc=0`.
- Ostatnia zmiana: poprawiono `pd10_mdp_rotdma_start()` (`+0x36c=0x0110200f`, `+0x370=+0x374=0x00020011`, `+0x378=0`, `+0x380=+0x388=0xc2004200`), dodano SYSRAM w `pd10_mdp_rdma0_start()` (`+0x384=0xc2001000`, `+0x388=0x1000`), ustawiono czysty bypass `0x8000` (`CRZ`/`PRZ0`/`VRZ0`) i jedno-bitowe `MOUT_SEL` (`RDMA0=0x04`, `PRZ0=0x01`, `BRZ=0x01..0x08`) dla `M5_RDMA0_PRZ0_R0`, `M5_RDMA0_PRZ0_1TO1`, `M5_JPG_BRZ_PRZ0_*` (ze zrzutem 4 słów `BRZ_W`) oraz `M5_JPG_BRZ_CRZ_R1_*`.
- Oczekiwane na urzadzeniu: pierwsze prawdziwe piksele `PIX_NZ>0`, `PIX_CRC!=0` (i/lub `ROT_WR>0`) na ścieżce `M5_RDMA0_PRZ0_*` i/lub `M5_JPG_BRZ_*` bez regresji audio/LCD (`LARB3`/`AUDIO_SRAM` nietknięte).
- Nastepny krok: uruchomić gate (`pd10-quality.py`), zbudować obraz w CI, wgrać na PD10 i sprawdzić `VCODEC_MDP_MTX` w `vcodec-probe.txt`.
