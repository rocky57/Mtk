# Modul: vcodec
- Etap: wdrożono patch stockowego toru `JpgDecHal` (`BRZ -> CRZ -> IPP -> VRZ0 -> RGBROT1`) oraz naprawiono rejestry `ROTDMA` (`+0x338=CLIP_W_H`, `+0x340=CLIP_OFS`, `+0x350/+0x358=CLIP_W/H_IN_BYTE`) w 1-bootowej macierzy `M3_*`.
- Slowa kluczowe logow: vcodec,VCODEC_DRV,VCODEC_MTX,VCODEC_JPG_MTX,VCODEC_MDP_MTX,VCODEC_VDEC_MTX,JPEG_HW,FHD_CHECK
- Ostatni dzialajacy punkt: `boot-30c37770/vcodec-probe.txt`: `M1_CLK_ID OK=1 CG0/1/2=00000000`, `M2_PRZ0_P*_R* DEC=1`, `BRZ=00070004`, `PRZ0=00008600`, `V1_VDEC_MFV_ALIVE OK=1`, `JPEG_HW rc=0`, `FHD_CHECK rc=0`.
- Ostatnia zmiana: dodano `PD10_RGB_ROT1_BASE`/`PD10_CRZ_BASE`/`PD10_VRZ0_BASE`/`PD10_IPP_BASE` w `pd10-vcodec-m4u.h` i 6-wariantową macierz `M3_STOCK_ROT1_*` / `M3_IPP_ROT0_*` / `M3_PRZ0_ROT0_*` z poprawionym `pd10_mdp_rotdma_start()` w `pd10-vcodec-drv.c`.
- Oczekiwane na urzadzeniu: jeden z wariantów `M3_*` (zwłaszcza `M3_STOCK_ROT1_B1`/`BF`) zwróci `DEC=1` i `PIX_NZ>0` (`PIX_CRC!=0`) — pierwsze sprzętowe piksele MDP w RAM bez naruszania `LARB3`/audio.
- Nastepny krok: zbudować obraz w CI, wgrać na PD10 i odczytać `VCODEC_MDP_MTX` z `vcodec-probe.txt`.
