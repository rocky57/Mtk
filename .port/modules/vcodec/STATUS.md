# Modul: vcodec
- Etap: Etap 2a wdrożony lokalnie — weryfikacja rejestracji `IRQ=32/33` (SPI 81/82 `LEVEL_LOW`) bez spurious + pełny komplet 7 zegarów (`LARB2` 68/69/134) i pasywny odczyt `VDEC+0x00/04`, `VENC+0x00/6c`, `LARB2+0x70/74` (nadal zero zapisów MMIO)
- Slowa kluczowe logow: vcodec,vdec,venc,mfv,m4u,larb2,c2084000,c2085000,mm10,irq
- Ostatni dzialajacy punkt: PD10 (`boot-8e718d43/vcodec-probe.txt`): Etap 1b przeszedł czysto (`CLK_OK=1`, `VDEC_0C=0`, `VDEC_10=0`, `VENC_78=0`, `LARB2_CON=00000801`, `LARB2_MMU=0`, `IRQ=32/33`).
- Ostatnia zmiana: dodano zegary `68/69/134` w `unified.dts`, rozszerzono `pd10-vcodec-probe.c` o pasywne odczyty + krótką rejestrację `request_irq`/`free_irq` z `disable_irq_nosync`, zaktualizowano `test-vcodec-policy.py`.
- Oczekiwane na urzadzeniu: `vcodec-probe.txt` z `VCODEC_PROBE=2A CLK_OK=1 VDEC_IRQ_OK=1 VENC_IRQ_OK=1 SPUR=0/0` i stabilnymi odczytami `VDEC`/`VENC`/`LARB2`.
- Nastepny krok: po potwierdzeniu czystych `IRQ` i `LARB2` przejść do Etapu 2b (projekt lekkiego M4U/LARB2 lub bezpieczny miękki reset bloku VDEC/JPEG).
