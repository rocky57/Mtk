# Modul: gpu
- Etap: Etap 4f — pierwsze realne wykonanie 3-instrukcyjnego shadera USSE (`LIMM r1,#0x4000` -> `STR [0x012C],r1` -> `NOP.END` z `libsrv_init.so 0x15734..0x15744`) podnoszącego pierwsze sprzętowe przerwanie `IRQ=31` (`SW_EVENT`) na CPU (przed testem CI + PD10 OTA)
- Slowa kluczowe logow: mali,gpu,drm,fbdev,egl,mesa,sgx,mmsys2,c2060000,larb3,gdc,bif,irq
- Ostatni dzialajacy punkt: PD10 (`/Volumes/Dane/PD10/Logs/boot-e7f3ebe6/sgx-probe.txt`, wgrane bez kabla przez OTA RECOVERY): Etap 4e-2 ZALICZONY w 100% (`BIF_4D=00008000/00000000(1)`, trafiony `PROBE_FAULT=0000e000/00800000(1)`, `POST_RST_IDLE=1`, `IRQ_SPURIOUS=0`, `DRM_RENDER_TEST=PASS`).
- Ostatnia zmiana: dodano instrukcje USSE `LIMM`/`STR` dla `SW_EVENT` w `pd10-sgx-policy.h`, obsługę `SW_EVENT` z `EVT_CLEAR` i licznikiem `IRQ_SW_HITS` w `pd10_sgx_probe_isr()` oraz uzbrojenie `EVT_ENABLE=0x4000` na czas Kick 1 w `pd10-sgx-probe.c`.
- Oczekiwane na urzadzeniu (przez OTA RECOVERY bez kabla USB): `STAGE4F_USSE=1 IRQ_SW_HITS=1 IRQ_EVT=00004000 IRQ_SPURIOUS=0 BIF_4D=00008000/00000000(1) PROBE_FAULT=0000e000/00800000(1) DRM_RENDER_TEST=PASS`.
- Nastepny krok: po potwierdzeniu pierwszego sprzętowego `IRQ=31` z shadera USSE przejść do **Etapu 5a** — przeniesienie uruchamiania zadań USSE/PDS z `probe()` do `ioctl` w DRM `/dev/dri/renderD128` (`submit` + wait na `IRQ=31`).
