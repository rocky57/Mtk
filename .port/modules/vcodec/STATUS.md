# Modul: vcodec
- Etap: Etap 3c-mtx wdrożony lokalnie (~90% kodu; na PD10 `MTX=1/1/1/0/1`, diagnozujemy `T4_JPEG_HW_DEC`) — 1-bootowa macierz 5 niezależnych wariantów `VCODEC_JPG_MTX` (`V1_FULL_SOI`, `V2_SOS_DATA`, `V3_BRP_END`, `V4_SOS_BRP`, `V5_POLL_RAW`)
- Slowa kluczowe logow: vcodec,VCODEC_DRV,VCODEC_MTX,VCODEC_JPG_MTX,jpg_codec,larb0,irq
- Ostatni dzialajacy punkt: PD10 (`boot-48520e0c/vcodec-probe.txt`): `pd10-vcodec-drv.ko` załadowany (`VCODEC_DRV=5`, `VCODEC_DEV=PRESENT`), `T1_CLK_LARB=1`, `T2_IRQ_CLEAN=1`, `T3_M4U_PT=1`, `T5_VDEC_VENC=1`; tylko `T4_JPEG_HW_DEC=0` (`STA=8ee11002 MCU=0 BRP=fffffffc IRQS=0 TBL_NZ=0 TMO=1`).
- Ostatnia zmiana: zastąpiono pojedynczy test w `pd10_vcodec_selftest_jpeg_hw()` macierzą `VCODEC_JPG_MTX` (`V1..V5`) z czystym `pd10_jpg_dec_hw_reset()` przed każdym wariantem, readbackiem `FILE`/`TBL`/`CTRL`/`LARB0` i pollingiem `V5_POLL_RAW`.
- Oczekiwane na urzadzeniu: `vcodec-probe.txt` z 5 liniami `VCODEC_JPG_MTX NAME=V1..V5` wskazującymi dokładną przyczynę `STA=8ee11002`.
- Nastepny krok: odczytać wyniki `V1..V5` z kolejnego `boot-*` i ustawić zwycięski wariant w `pd10_vcodec_jpeg_run_hw()`.
