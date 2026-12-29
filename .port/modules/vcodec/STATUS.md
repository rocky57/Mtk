# Modul: vcodec
- Etap: Etap 4/5 domknięty (`JPEG_HW rc=0`, `FHD_CHECK rc=0`); wdrożono patch 1-bootowej macierzy MDP (`MMSYS1 CG_CLR0/1/2` + `LARB1` + `BRZ+0x00`/`+0x220`) oraz test żywotności H.264 MFV (`V1_VDEC_MFV_ALIVE`).
- Slowa kluczowe logow: vcodec,VCODEC_DRV,VCODEC_MTX,VCODEC_JPG_MTX,VCODEC_MDP_MTX,VCODEC_VDEC_MTX,JPEG_HW,FHD_CHECK
- Ostatni dzialajacy punkt: `boot-2ffd74ba/vcodec-probe.txt`: `MTX=1/1/1/1/1/1`, `JPEG_HW rc=0`, `FHD_CHECK rc=0`.
- Ostatnia zmiana: poprawiono błędne offsety `MMSYS1_CG_CON/CLR` (`+0x00/+0x04/+0x08` i `+0x20/+0x24/+0x28`), dodano zegary `LARB1`, `BRZ_EN` (`+0x00`) i `BRZ_MOUT_EN` (`+0x220`), oraz dodano sondę `V1_VDEC_MFV_ALIVE` (`[VDEC+0x00]=1` self-clearing reset) w `pd10-vcodec-drv.c`.
- Oczekiwane na urzadzeniu: `M1_CLK_ID OK=1` z żywymi rejestrami `LARB1`/`BRZ`/`ROT0`, `M2_JPG_BRZ_DMA` z `PIX_NZ>0` lub stanem `MOUT`, oraz `V1_VDEC_MFV_ALIVE OK=1 RST_CLR=1`.
- Nastepny krok: odczytać `VCODEC_MDP_MTX` i `VCODEC_VDEC_MTX` z kolejnego boota; po potwierdzeniu `VDEC` + `MDP` zbudować ścieżkę H.264 + YUV->RGB565 dla odtwarzacza YouTube.
