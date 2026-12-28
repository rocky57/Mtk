# Modul: vcodec
- Etap: Etap 4/5 domknięty (`boot-2b684605`: `MTX=1/1/1/1/1/1`, `JPEG_HW rc=0 int=0x00000001 mcu=1`, `FHD_CHECK rc=0`); start etapu MDP wyjścia pikseli (`JPG_DEC -> BRZ -> RGB_ROT0`).
- Slowa kluczowe logow: vcodec,VCODEC_DRV,VCODEC_MTX,VCODEC_JPG_MTX,VCODEC_MDP_MTX,JPEG_HW,FHD_CHECK
- Ostatni dzialajacy punkt: `boot-2b684605/vcodec-probe.txt`: `MTX=1/1/1/1/1/1`, `JPEG_HW rc=0`, `FHD_CHECK rc=0`.
- Ostatnia zmiana: dodano zegary `108/121/122` (`rgb-rot0`, `brz-mout`, `brz`) w `clk-mt6575-pd10.c` oraz 1-bootową sondę `VCODEC_MDP_MTX` (`M1_CLK_ID`, `M2_JPG_BRZ_DMA`) w `pd10-vcodec-drv.c`.
- Oczekiwane na urzadzeniu: `M1_CLK_ID OK=1` (odblokowane zegary `BRZ`/`RGB_ROT0` i żywe rejestry) oraz wynik `M2_JPG_BRZ_DMA` (`DEC`, `PIX_NZ`, `PIX_CRC`, `BRZ_STA`, `ROT0_STA`).
- Nastepny krok: odczytać `VCODEC_MDP_MTX` z kolejnego boota; dopiąć format/routing `BRZ_MOUT -> RGB_ROT0` i po `PIX_NZ > 0` podpiąć `/dev/pd10-vcodec` pod `pd10-photo.h`.
