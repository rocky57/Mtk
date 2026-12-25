# Modul: vcodec
- Etap: Etapy 3c-mtx + 4 + 5 + Full HD (1920x1080) fundament wdrożone lokalnie — macierz `VCODEC_JPG_MTX` (`V1..V5`), pule buforów 32×8 MiB (limit 48 MiB) + `CACHE_SYNC` + self-test `T6_FHD_1080P_BUF` (3.0 MiB DMA + 766 stron M4U), parser H.264 Annex-B SPS + kalkulator DPB L4.1, skaler YUV420→RGB565 (`pd10-yuv-rgb565.h`) i `pd10-vcodec-ctl fhd-check`
- Slowa kluczowe logow: vcodec,VCODEC_DRV,VCODEC_MTX,VCODEC_JPG_MTX,T6_FHD_1080P_BUF,jpg_codec,larb0,irq
- Ostatni dzialajacy punkt: PD10 (`boot-48520e0c/vcodec-probe.txt`): `pd10-vcodec-drv.ko` załadowany (`VCODEC_DRV=5`, `VCODEC_DEV=PRESENT`), `T1_CLK_LARB=1`, `T2_IRQ_CLEAN=1`, `T3_M4U_PT=1`, `T5_VDEC_VENC=1`; tylko `T4_JPEG_HW_DEC=0` (`STA=8ee11002`).
- Ostatnia zmiana: rozszerzono `pd10-vcodec-m4u.h` o `pd10_vdec_calc_geom()` i `pd10_h264_sps_parse()`, `pd10-vcodec-uapi.h` i `pd10-vcodec-drv.c` o 32 bufory / 8 MiB / limit 48 MiB, `PD10_VCODEC_IOCTL_CACHE_SYNC` i `T6_FHD_1080P_BUF`, dodano `media/pd10-yuv-rgb565.h` oraz `fhd-check` w `media/pd10-vcodec-ctl.c`.
- Oczekiwane na urzadzeniu: `vcodec-probe.txt` z `VCODEC_JPG_MTX NAME=V1..V5` oraz `T6_FHD_1080P_BUF OK=1 FRAME_B=3133440 DPB_N=6 M4U_MAP=1`.
- Nastepny krok: odczytać wyniki `V1..V5` i `T6_FHD_1080P_BUF` z kolejnego `boot-*`; dla pełnego odtwarzania H.264 1080p nadal wymagany będzie otwarty dekoder strumienia H.264 (userspace VDEC/FFmpeg).
