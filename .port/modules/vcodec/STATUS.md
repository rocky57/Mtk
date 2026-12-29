# Modul: vcodec
- Etap: wdrożono patch pełnej ścieżki MDP `JPG_DEC -> BRZ -> BRZ_MOUT -> PRZ0_ISEL (MMSYS1+0x114) -> PRZ0 (0xc2099000, tryb 1:1 bypass 0x8600) -> PRZ0_MOUT (MMSYS1+0x160..+0x16c) -> RGB_ROT0` z niezależną macierzą 1-bootową `M2_PRZ0_P0..3_R0..1`.
- Slowa kluczowe logow: vcodec,VCODEC_DRV,VCODEC_MTX,VCODEC_JPG_MTX,VCODEC_MDP_MTX,VCODEC_VDEC_MTX,JPEG_HW,FHD_CHECK
- Ostatni dzialajacy punkt: `boot-36c173b4/vcodec-probe.txt`: `M2_S0..S3` `DEC=1`, `INT=0x01`, `MCU=1`, `BRZ=00000001/00070004/00100010`, `ROT0=00330000/80000031/00000001`, `V1_VDEC_MFV_ALIVE OK=1 RST_CLR=1`, `JPEG_HW rc=0`, `FHD_CHECK rc=0`.
- Ostatnia zmiana: dodano `PD10_PRZ0_BASE 0xc2099000U` w `pd10-vcodec-m4u.h` i rozszerzono `pd10_vcodec_selftest_mdp_brz()` w `pd10-vcodec-drv.c` o `PRZ0` bypass + `PRZ0_MOUT` + macierz `PSEL 0..3 x RSEL 0..1` z `udelay(200)` i pełnym save/restore.
- Oczekiwane na urzadzeniu: jeden z wariantów `M2_PRZ0_P*_R*` zwróci `DEC=1` i `PIX_NZ>0` (`PIX_CRC!=0`) — pierwsze sprzętowe piksele MDP w RAM bez naruszania `LARB3`/audio.
- Nastepny krok: zbudować obraz w CI, wgrać na PD10 i odczytać `VCODEC_MDP_MTX` z `vcodec-probe.txt`.
