# Modul: vcodec
- Etap: Etap 3b wdrożony lokalnie (~55% bring-upu Vcodec/HW-JPEG) — zegary LARB0 (`72/136`) + pasywna macierz MMIO `SMI_LARB0` (`0xc2081000`), `JPG_DMA` (`0xc208e000`) i `JPG_CODEC` (`0xc209b000`) w `pd10-vcodec-probe.c` + aktualizacja `unified.dts` i testów
- Slowa kluczowe logow: vcodec,vdec,venc,mfv,m4u,larb2,larb0,jpeg,jpg_dma,jpg_codec,c2084000,c2081000,c208e000,c209b000,irq
- Ostatni dzialajacy punkt: PD10 (`boot-18b9b94d/vcodec-probe.txt`): Etap 3a przeszedł w 100% (`VCODEC_PROBE=3A CLK_OK=1`, 10 zegarów, `LARB2=00000000/00000801/...`, `IRQ=32/33/34/35 OK=1/1/1/1 SPUR=0/0/0/0`, `M4U_PT_OK=1 JPEG_PARSE_OK=1 VCODEC_DEV=1`).
- Ostatnia zmiana: dodano `PD10_JPG_DMA_BASE`/`PD10_JPG_CODEC_BASE` w `pd10-vcodec-m4u.h`, zegary `72/136` i regiony `smi-larb0`/`jpeg-dma`/`jpeg-codec` w `unified.dts`, pasywny odczyt `LARB0`/`JPG_DMA`/`JPG_CODEC` (`VCODEC_PROBE=3B`) w `pd10-vcodec-probe.c` oraz asercje w `test-vcodec-policy.py` i `test-vcodec-drv.py`.
- Oczekiwane na urzadzeniu: `vcodec-probe.txt` z `VCODEC_PROBE=3B CLK_OK=1 ... LARB0_PRESENT=1 LARB0=... JPG_DMA_PRESENT=1 JPG_DMA=... JPG_CODEC_PRESENT=1 JPG_CODEC=... OK=1/1/1/1 SPUR=0/0/0/0 VCODEC_DEV=1` bez regresji wyświetlania.
- Nastepny krok: po potwierdzeniu niezerowych/spójnych sygnatur `JPG_DMA` i `JPG_CODEC` w `boot-*` przejść do **Etapu 3c** (pierwszy sprzętowy dekod JPEG do RAM przez `/dev/pd10-vcodec`).
