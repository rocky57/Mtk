# Modul: gpu
- Etap: Etap 4f-4 — `0x0D00=0x00008180` (`SysCacheBypass`) + 2-stopniowy `SOFT_RESET` (`0x3ffff->0x3fffe->InvalDC->0`) + kolejność `InitPart2` 1:1 z `libsrv_init.so` (przed CI + OTA PD10)
- Slowa kluczowe logow: mali,gpu,drm,fbdev,egl,mesa,sgx,mmsys2,c2060000,larb3,gdc,bif,irq
- Ostatni dzialajacy punkt: PD10 (`boot-a605b871/sgx-probe.txt`): `PDS_W0=0020000f` nienaruszony, `KICK_VAL=00000000`, ale `IRQ_SW_HITS=0`, `USE_FAULT=0`, `IDLE_4D=0` — dezasemblacja `pvrsrvkm.ko` (`0x17e0c`, `0x13f3c`) ujawniła brak `0x0D00=0x00008180` i złą kolejność `0x0A00`.
- Ostatnia zmiana: dodano `PD10_SGX_SOFT_RESET_BIF_UP` i `PD10_SGX_MNE_SYSCACHE_BYP` w `pd10-sgx-policy.h`, wdrożono stockowy reset + kolejność `InitPart2` + logi `D00=`/`CLK_4D=` oraz izolację `EDM_ADDR` w Kick 2B w `pd10-sgx-probe.c`.
- Oczekiwane na urzadzeniu: `D00=00008180`, `STAGE4F_USSE=1 IRQ_SW_HITS=1 IRQ_EVT=00004000 USE_FAULT=.../00401000(1)` i `IDLE_4D=1`.
- Nastepny krok: po potwierdzeniu `IRQ_SW_HITS=1` przejść do **Etapu 5a** (`ioctl SUBMIT` w `/dev/dri/renderD128` + pierwszy widoczny obraz z SGX531 na `/dev/fb0`).
