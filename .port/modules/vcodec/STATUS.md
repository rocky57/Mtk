# Modul: vcodec
- Etap: Etap 2b wdrożony lokalnie — pasywny odczyt M4U LARB2 (`+0x800..+0xa24`) + test IRQ SPI 79 (`LEVEL_LOW`) + aktywacja `/dev/pd10-vcodec` (`INFO`, `HW_LOCK`/`HW_UNLOCK`, `WAIT_IRQ`, `BUF_ALLOC`/`BUF_FREE` w trybie bypass DMA, zero zapisów MMIO)
- Slowa kluczowe logow: vcodec,vdec,venc,mfv,m4u,larb2,c2084000,c2085000,mm10,irq
- Ostatni dzialajacy punkt: PD10 (`boot-707f5d60/vcodec-probe.txt`): Etap 2a przeszedł 100% czysto (`VCODEC_PROBE=2A CLK_OK=1 LARB2=00000000/00000801/00000000/00000000/00000000 IRQ=32/33 VDEC_IRQ_OK=1 VENC_IRQ_OK=1 IRQ_RET=0/0 SPUR=0/0`).
- Ostatnia zmiana: rozszerzono `smi-larb2` do `0x1000` i dodano SPI 79 w `unified.dts`, zintegrowano `pd10-vcodec-m4u.h` + `pd10-vcodec-uapi.h` i `/dev/pd10-vcodec` w `pd10-vcodec-probe.c`, dodano `VCODEC_DEV` w `init` oraz zaktualizowano `test-vcodec-policy.py`.
- Oczekiwane na urzadzeniu: `vcodec-probe.txt` z `VCODEC_PROBE=2B CLK_OK=1 VDEC_IRQ_OK=1 VENC_IRQ_OK=1 M4U_IRQ_OK=1 SPUR=0/0/0 VCODEC_DEV=1` (`VCODEC_DEV=PRESENT`) i stabilnymi odczytami `M4U=...`.
- Nastepny krok: po potwierdzeniu czystego M4U/SPI 79 i `/dev/pd10-vcodec` przejść do **Etapu 3a** (sprzętowy dekoder JPEG: blok MMIO + IRQ SPI 16 + pierwszy sprzętowy dekod testowy baseline SOF0).
