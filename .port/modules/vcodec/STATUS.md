# Modul: vcodec
- Etap: wdrożono krok `M7_*` — fabryczny warm reset `+0x38=2` + errata `RGBROT` `+0x368`, poprawiona sekwencja `RDMA0` (`CFG=0 -> 0x00070080`, `+0x20=0`, `+0x78=1/0`) i telemetria `RPOS`/`IPOS`/`Q40`/`LM4U` w `pd10-vcodec-drv.c`.
- Slowa kluczowe logow: vcodec,VCODEC_DRV,VCODEC_MTX,VCODEC_JPG_MTX,VCODEC_MDP_MTX,VCODEC_VDEC_MTX,JPEG_HW,FHD_CHECK
- Ostatni dzialajacy punkt: `boot-3cbff235`: `M1_CLK_ID OK=1`, `M4_SYSRAM_RW OK=1`, `RGBROT0/1` przyjęły push (`Q=1`, `QSTA=00000010`), `JPG_DEC->BRZ` (`BRZ_WR=96`, `BRZ_W=80808080`), `V1_VDEC_MFV_ALIVE OK=1`, `JPEG_HW rc=0`, `FHD_CHECK rc=0`.
- Ostatnia zmiana: zastąpiono `STOP=1`/hard-reset fabrycznym `pd10_mdp_warm_reset(base, is_rgbrot)` (z erratą `+0x368` dla `RGBROT0/1`), ustawiono w `pd10_mdp_rdma0_start()` kolejność z `RDMA_I::_Config` (`CFG=0 -> 0x00070080`, `+0x20=0`, `+0x78=1/0`, push 3 słów) i dodano telemetrię `RPOS`/`IPOS`/`Q40`/`LM4U` (read-only) w macierzy `M7_*`.
- Oczekiwane na urzadzeniu: `RDMA0 Q=1/1` oraz pierwsze piksele `PIX_NZ>0`, `PIX_CRC!=0`, `ROT_WR>0` (lub jednoznaczna diagnoza z `RPOS`/`IPOS`/`LM4U`) przy `JPEG_HW rc=0`, `V1_VDEC_MFV_ALIVE OK=1`, `FHD_CHECK rc=0` i braku regresji audio/LCD.
- Nastepny krok: zbudować obraz w CI, wgrać na PD10 i odczytać `VCODEC_MDP_MTX` (`M7_*`) z `vcodec-probe.txt`.
