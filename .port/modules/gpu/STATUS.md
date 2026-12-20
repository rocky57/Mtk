# Modul: gpu
- Etap: Etap 4e-2 — pełne odblokowanie DMS/EDM ze stockowego `libsrv_init.so 0x18c0..0x1a1c` (`0x0A74=0x00208200`, `0x04E8=0x00000100`, `0x0A70=0x00013c01`, `0x0A58=0x2204f00f`) przed `EVENT_KICK=1` + wyzerowanie w kolejności `SGXDeinitialise` (przed testem CI + PD10 OTA)
- Slowa kluczowe logow: mali,gpu,drm,fbdev,egl,mesa,sgx,mmsys2,c2060000,larb3,gdc,bif,irq
- Ostatni dzialajacy punkt: PD10 (`/Volumes/Dane/PD10/Logs/boot-4e9cad52/sgx-probe.txt`): `CLKGATE_OK=1`, `USE15/PDS_EXEC/KICKER` OK, `DRM_RENDER_TEST=PASS`, zero zawieszenia (DMS `0x0A58`/`0x0A70` były jeszcze `0`).
- Ostatnia zmiana: dodano stałe `PD10_SGX_DMS_G1`/`MNE_CTRL`/`EDM_CTRL`/`DMS_CTRL` w `pd10-sgx-policy.h` oraz zapis przed Kick 1/Kick 2 i czysty deinit (`0x0A58->0x0A68->0x0A6C->0x0A70`) w `pd10-sgx-probe.c`.
- Oczekiwane na urzadzeniu (już przez OTA RECOVERY bez kabla USB): Kick 1 czyste `BIF_4D=00008000/00000000(1)` po `DOUTU -> USSE NOP.END`, Kick 2 trafiony `PROBE_FAULT=.../00800000(1)`, `POST_RST_IDLE=1`, `DRM_RENDER_TEST=PASS`.
- Nastepny krok: po potwierdzeniu żywego `DOUTU -> USSE` + `PROBE_FAULT` przejść do Etapu 4f — shader USSE zapisujący magiczne słowo do DRAM i podnoszący `IRQ=31` (`SW_EVENT`).
