# Modul: gpu
- Etap: Etap 4f-3 — rozdzielenie 4-bajtowego `EVENT_KICKER` (`0x0AC4` → `0x00400f00`) od `pds_code[0]` (`0x00400000`) + zerowanie `USE_CODE_BASE0..14` + odczyt `PDS_W0`/`KICK_VAL` (przed testem CI + szybkie OTA PD10)
- Slowa kluczowe logow: mali,gpu,drm,fbdev,egl,mesa,sgx,mmsys2,c2060000,larb3,gdc,bif,irq
- Ostatni dzialajacy punkt: PD10 (`boot-a2707a9a/sgx-probe.txt`): `USE_FAULT=00008000/00000000(0)` dowiódł kolizji `0x0AC4` (`EVENT_KICKER`) z `pds_code[0]` pod `0x00400000` (potwierdzonej w `libsrv_init.so 0xbe8/0x167cd`).
- Ostatnia zmiana: wydzielono `PD10_SGX_EVENT_KICKER_VA=0x00400f00U` w `pd10-sgx-policy.h`, wyzerowano `USE_CODE_BASE0..14` i dodano odczyt `PDS_W0`/`KICK_VAL` w `pd10-sgx-probe.c`.
- Oczekiwane na urzadzeniu: `STAGE4F_USSE=1 IRQ_SW_HITS=1 IRQ_EVT=00004000 USE_FAULT=.../00401000(1) PDS_W0=0020000f DRM_RENDER_TEST=PASS`.
- Nastepny krok: po potwierdzeniu `IRQ_SW_HITS=1` przejść do **Etapu 5a** (`ioctl SUBMIT` w `/dev/dri/renderD128` + pierwszy widoczny obraz z SGX531 na `/dev/fb0`).
