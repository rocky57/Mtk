# Modul: gpu
- Etap: Etap 5a wdrożony lokalnie — pierwszy zapis z shadera USSE (`LIMM` + `ST [r1+0/4], r2` + `IDF`/`WDF`) przez BIF MMU `PT[2]` (`0x00402000`) do koherentnego RAM (`0xdeadbeef`, `0x53475831`)
- Slowa kluczowe logow: mali,gpu,drm,fbdev,egl,mesa,sgx,mmsys2,c2060000,larb3,gdc,bif,irq
- Ostatni dzialajacy punkt: PD10 (`boot-83404da7/sgx-probe.txt`): **Etap 4f-7 przeszedł 100% czysto** — `BIF_4D=00008000/00000000(1)`, `STAGE4F_USSE=1 IRQ_SW_HITS=1 IRQ_EVT=80004000`, `CLK_4D=00000008`, `PROBE_FAULT=0000e000/00800000(1)`.
- Ostatnia zmiana: dodano enkodery `LIMM`/`ST` + stałe `IDF`/`WDF` w `pd10-sgx-policy.h`, stronę wyjściową `PT[2]` (`0x00402000`) i zapis `OUT0/OUT1` w shaderze USSE w `pd10-sgx-probe.c` oraz testy 1:1 ze stockowym `libsrv_init.so` w `test-sgx-policy.py`.
- Oczekiwane na urzadzeniu: `BIF_4D=00008000/00000000(1)`, `IRQ_SW_HITS=1`, `CLK_4D=00000008` oraz `STAGE5A_MEM=1 OUT0=deadbeef OUT1=53475831 OUT_OK=1`.
- Nastepny krok: po potwierdzeniu zapisu USSE -> RAM przejść do **Etapu 5b** (`DRM_IOCTL_PD10_SGX_SUBMIT` + pierwszy widoczny obraz wyrenderowany przez SGX531 na `/dev/fb0`).
