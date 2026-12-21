# Modul: gpu
- Etap: Etap 4f-5 wdrożony lokalnie — dodano brakujące słowo wyrównania `pds_code[3] = 0U` (układ 24 B z `libsrv_init.so 0x162ac`: `DOUTU` na `+0x10`, `HALT` na `+0x14`)
- Slowa kluczowe logow: mali,gpu,drm,fbdev,egl,mesa,sgx,mmsys2,c2060000,larb3,gdc,bif,irq
- Ostatni dzialajacy punkt: PD10 (`boot-c20e7b3d/sgx-probe.txt`): `D00=00008180`, `PROBE_FAULT=00800000(1)` z samego `EDM_ADDR`, `CLK_4D=00000008` i `PDS_PC=0->4` dowiodły, że PDS startował na `+0x10` (`pds_code[4]` = `HALT`), pomijając `DOUTU` w `pds_code[3]`.
- Ostatnia zmiana: dodano `pds_code[3] = 0U` i przesunięto `DOUTU`/`HALT` na `pds_code[4]`/`pds_code[5]` w `pd10-sgx-probe.c` + asercja w `test-sgx-policy.py`.
- Oczekiwane na urzadzeniu: `PDS_PC=00000000->00000008`, `STAGE4F_USSE=1 IRQ_SW_HITS=1 IRQ_EVT=00004000 USE_FAULT=.../00401000(1)`.
- Nastepny krok: po potwierdzeniu `IRQ_SW_HITS=1` przejść do **Etapu 5a** (`ioctl SUBMIT` w `/dev/dri/renderD128` + pierwszy widoczny obraz z SGX531 na `/dev/fb0`).
