# Modul: vcodec
- Etap: wdrożono krok `M8_*` — `HardReset` (`+0x38=1->0`) + `WarmReset` (`+0x38=2` + errata `+0x368`), warianty `RDMA0` 1-word (`0x00010080`) vs 3-word (`0x00070080`) vs direct oraz ślad `RQ0..3`/`PRZ0` w `pd10-vcodec-drv.c`.
- Slowa kluczowe logow: vcodec,VCODEC_DRV,VCODEC_MTX,VCODEC_JPG_MTX,VCODEC_MDP_MTX,VCODEC_VDEC_MTX,JPEG_HW,FHD_CHECK
- Ostatni dzialajacy punkt: `boot-69f59e8e`: `LM4U=00000000` (M4U na `LARB1` wyłączone), `M1_CLK_ID OK=1`, `M4_SYSRAM_RW OK=1`, `JPG_DEC->BRZ` (`BRZ_WR=96`, `BRZ_W=80808080`), `V1_VDEC_MFV_ALIVE OK=1`, `JPEG_HW rc=0`, `FHD_CHECK rc=0`.
- Ostatnia zmiana: połączono `HardReset` (`+0x38=1->0`, czyszczenie FIFO) z `WarmReset` (`+0x38=2` + errata `+0x368`) w `pd10_mdp_reset()`, dodano warianty `M8_RDMA0_{1W,3W,1W_1TO1,DIR}` + `M8_JPG_BRZ_PRZ0_*` na czystej kolejce oraz ślad `RQ0..3` i odczyt `PRZ0` (`+0x08`).
- Oczekiwane na urzadzeniu: `Q=1` na każdym teście `RGBROT0/1`, `RDMA0 Q=1/1` oraz pierwsze piksele `PIX_NZ>0`, `PIX_CRC!=0`, `ROT_WR>0` (lub dokładny ślad `RQ0..3`/`RPOS`/`IPOS`) bez regresji audio/LCD.
- Nastepny krok: po wgraniu obrazu odczytać `VCODEC_MDP_MTX` (`M8_*`) z `vcodec-probe.txt`.
