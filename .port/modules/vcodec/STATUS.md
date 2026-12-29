# Modul: vcodec
- Etap: wdrożono 1-bootową bisekcję `M4_*` (`M4_SYSRAM_RW`, `M4_JPG_BRZ_ROT1`, `M4_RDMA0_M2M`) oraz poprawkę `rot+0x368=0x80000032` (RGB565) w `pd10-vcodec-drv.c`.
- Slowa kluczowe logow: vcodec,VCODEC_DRV,VCODEC_MTX,VCODEC_JPG_MTX,VCODEC_MDP_MTX,VCODEC_VDEC_MTX,JPEG_HW,FHD_CHECK
- Ostatni dzialajacy punkt: `boot-1ac4ddd1/vcodec-probe.txt`: `M1_CLK_ID OK=1 CG0/1/2=00000000`, `M3_* DEC=1 BRZ=00070004 ROT=00330000/00000001 PIX_NZ=0`, `V1_VDEC_MFV_ALIVE OK=1`, `JPEG_HW rc=0`, `FHD_CHECK rc=0`.
- Ostatnia zmiana: poprawiono `rot+0x368` z `0x80000031` (RGB888) na `0x80000032` (RGB565), dodano test R/W dolnych 32 KiB MDP SYSRAM (`0xc2000000..0xc2007fff`, 192 KiB poniżej `AUDIO_SRAM_PA`), sentinele `BRZ_WR`/`ROT_WR` oraz niezależne testy M2M `M4_RDMA0_PRZ0_R0/R1` i `M4_RDMA0_CRZ_ROT1` (`pd10_mdp_rdma0_start()`).
- Oczekiwane na urzadzeniu: w 1 boocie `M4_SYSRAM_RW` + `BRZ_WR`/`ROT_WR` wskażą dokładnie hop zatrzymania danych (`JPG_DEC->BRZ` vs `MDP->ROTDMA->RAM`), a `M4_RDMA0_*` lub poprawione `M4_JPG_*` zwróci pierwsze `PIX_NZ>0` w RAM.
- Nastepny krok: zbudować obraz w CI, wgrać na PD10 i odczytać `VCODEC_MDP_MTX` z `vcodec-probe.txt`.
