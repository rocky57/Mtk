# Modul: vcodec
- Etap: Etap 3b-mtx wdrożony lokalnie (~55% bring-upu Vcodec/HW-JPEG) — 1-bootowa macierz diagnostyczna `VCODEC_MTX` (5 niezależnych testów: `T1_CLK_LARB`, `T2_JPG_MMIO`, `T3_VDEC_VENC`, `T4_IRQ_CLEAN`, `T5_M4U_JPEG_SW`)
- Slowa kluczowe logow: vcodec,VCODEC_MTX,VCODEC_PROBE,larb0,larb2,jpg_dma,jpg_codec,vdec,venc,irq
- Ostatni dzialajacy punkt: PD10 (`boot-18b9b94d/vcodec-probe.txt`): Etap 3a przeszedł w 100% (`VCODEC_PROBE=3A CLK_OK=1`, `IRQ=32/33/34/35 OK=1/1/1/1 SPUR=0/0/0/0`, `M4U_PT_OK=1 JPEG_PARSE_OK=1 VCODEC_DEV=1`).
- Ostatnia zmiana: dodano 5-testową macierz `VCODEC_MTX` w `pd10-vcodec-probe.c` (zegary LARB0 `72/136`, pasywny odczyt `SMI_LARB0`, `JPG_DMA`, `JPG_CODEC`, `VDEC/VENC`, `IRQ`, `M4U_PT`/`JPEG_PARSE`).
- Oczekiwane na urzadzeniu: `vcodec-probe.txt` z `VCODEC_PROBE=3B` oraz 5 liniami `VCODEC_MTX NAME=... OK=1`.
- Nastepny krok: po odczycie wyników macierzy z `boot-*` przejść do **Etapu 3c** (pierwszy sprzętowy dekod JPEG do RAM przez `/dev/pd10-vcodec`).
