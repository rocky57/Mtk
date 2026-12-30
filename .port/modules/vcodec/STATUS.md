# Modul: vcodec
- Etap: wdrożono krok `M14_*` — ślad kolejki `RDMA0 RQ[0..3]` + `R40` oraz macierz `CFG 0x70080/0x78080/0x70180` i `M14_DIR_RDMA_SROT` w `pd10-vcodec-drv.c`.
- Slowa kluczowe logow: vcodec,VCODEC_DRV,VCODEC_MTX,VCODEC_JPG_MTX,VCODEC_MDP_MTX,VCODEC_VDEC_MTX,JPEG_HW,FHD_CHECK
- Ostatni dzialajacy punkt: `boot-a83d73d2`: `M13_*` dały `Q=0/1` (zablokowane ładowanie 3 słów do kolejki `RDMA0`); `V1_VDEC_MFV_ALIVE OK=1`, `JPEG_HW rc=0`, `FHD_CHECK rc=0`.
- Ostatnia zmiana: dodano `RQ=%x/%x/%x/%x` i `R40=%08x/%08x` do logu `VCODEC_MDP_MTX` oraz zastąpiono `M13_*` 4 testami `M14_*`.
- Oczekiwane na urzadzeniu: `Q=1/1` na `RDMA0` oraz ślad `RQ[0..3]` / `REQ0/REQ1` / `PIX_NZ>0` bez regresji audio/LCD/JPEG/VDEC.
- Nastepny krok: po wgraniu obrazu odczytać `M14_*` z `vcodec-probe.txt`.
