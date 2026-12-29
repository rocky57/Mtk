# Modul: vcodec
- Etap: wdrożono patch 1-boot macierzy MDP (`M2_JPG_BRZ_S0..S3`): pełny `BRZ::_Config` (MDP SYSRAM `0xc2000000`, `+0x08/+0x10/+0x14..+0x20`), `MMSYS1+0x228` (`BRZ_MOUT_SEL`), `MMSYS1+0x128` (`RGB_ROT0_SEL = 0..3`) oraz `ROTDMA_I::_Config` (`+0x18/+0x20/+0x200/+0x300/+0x308/+0x368/+0x36c/+0x370/+0x374`, SYSRAM `0xc2004000` z dala od `AUDIO_SRAM_PA=0xc2038000`).
- Slowa kluczowe logow: vcodec,VCODEC_DRV,VCODEC_MTX,VCODEC_JPG_MTX,VCODEC_MDP_MTX,VCODEC_VDEC_MTX,JPEG_HW,FHD_CHECK
- Ostatni dzialajacy punkt: `boot-dc65dd55/vcodec-probe.txt`: żywe `BRZ` (`00000001/00000005`), żywe `ROT0` (`+0x30=1`, `+0x318=0x047bb000`), `LARB1/2=0x801`, `V1_VDEC_MFV_ALIVE OK=1 RST_CLR=1`, `JPEG_HW rc=0`, `FHD_CHECK rc=0`.
- Ostatnia zmiana: rozszerzono `pd10_vcodec_selftest_mdp_brz()` w `current/payload/module/pd10-vcodec-drv.c` o niezależną macierz `M2_JPG_BRZ_S0..S3` z pełnym reset/save/restore.
- Oczekiwane na urzadzeniu: jeden z wariantów `M2_JPG_BRZ_S0..S3` w `vcodec-probe.txt` zwróci `DEC=1` i `PIX_NZ>0` (`PIX_CRC!=0`) bez zakłócania `LARB3`/audio.
- Nastepny krok: zbudować obraz w CI, wgrać na PD10 i odczytać `VCODEC_MDP_MTX` z `vcodec-probe.txt`.
