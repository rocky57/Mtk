# Modul: vcodec
- Etap: Etap 3a wdrożony lokalnie (~45% bring-upu Vcodec/HW-JPEG) — poprawka SPI 79 `LEVEL_HIGH` + eksport i test 3 zegarów HW-JPEG (`120/123/124`) + test IRQ SPI 16 (`jpeg_driver`) + in-kernel self-test tablicy stron M4U 64 MiB (`M4U_PT_OK`) i parsera baseline SOF0 JPEG (`JPEG_PARSE_OK`) + działające `/dev/pd10-vcodec`
- Slowa kluczowe logow: vcodec,vdec,venc,mfv,m4u,larb2,jpeg,c2084000,c2085000,mm10,mm11,irq
- Ostatni dzialajacy punkt: PD10 (`boot-1f3ade36/vcodec-probe.txt`): Etap 2b uruchomił `/dev/pd10-vcodec` (`VCODEC_DEV=PRESENT`), przeczytał rejestry M4U LARB2, `VDEC`/`VENC` `SPUR=0/0`, a `M4U` SPI 79 wymagał `LEVEL_HIGH` (`4`).
- Ostatnia zmiana: wyeksportowano zegary `120/123/124` w `clk-mt6575-pd10.c`, poprawiono SPI 79 na `LEVEL_HIGH` (`4`) i dodano zegary/IRQ JPEG SPI 16 w `unified.dts`, dodano self-testy `M4U_PT_OK` i `JPEG_PARSE_OK` + test IRQ SPI 16 w `pd10-vcodec-probe.c`, zaktualizowano `pd10-vcodec-drv.c` i `test-vcodec-policy.py`.
- Oczekiwane na urzadzeniu: `vcodec-probe.txt` z `VCODEC_PROBE=3A CLK_OK=1 ... OK=1/1/1/1 SPUR=0/0/0/0 M4U_PT_OK=1 JPEG_PARSE_OK=1 VCODEC_DEV=1`.
- Nastepny krok: po potwierdzeniu 10 zegarów i 4 czystych IRQ przejść do **Etapu 3b** (podpięcie fizycznego bloku MMIO sprzętowego dekodera JPEG i pierwszy sprzętowy dekod JPEG do RAM).
