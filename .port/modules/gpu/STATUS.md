# Modul: gpu
- Etap: Etap 4f-2 — shader USSE `r0` (`0x029bc` z `libsrv_init.so`), pełna sekwencja 6 zerowanych rejestrów `SGXInitialise`, `EVT_CLEAR=0x80004000` oraz test fetchu USSE `USE_FAULT` (`0x00401000`) (przed testem CI + szybkie OTA PD10)
- Slowa kluczowe logow: mali,gpu,drm,fbdev,egl,mesa,sgx,mmsys2,c2060000,larb3,gdc,bif,irq
- Ostatni dzialajacy punkt: PD10 (`/Volumes/Dane/PD10/Logs/boot-419485f3/sgx-probe.txt`): Etap 4f uruchomił się czysto (`PDS_PC=00000000->00000004`, `BIF_4D=00008000/00000000(1)`, `PROBE_FAULT=00800000(1)`, `DRM_RENDER_TEST=PASS`), ale `IRQ_SW_HITS=0` przez użycie `r17` zamiast `r0` i brak 6 rejestrów `SGXInitialise`.
- Ostatnia zmiana: przełączono shader na `r0` (`00004000`/`2000004b`), dodano `0x0110/0x013C/0x0A78/0x0A7C/0x0A80/0x0ACC=0`, `EVT_CLEAR=0x80004000` w ISR oraz Kick 2A (`pt_cpu[1]=0` -> `USE_FAULT`).
- Oczekiwane na urzadzeniu (przez szybkie OTA RECOVERY): `STAGE4F_USSE=1 IRQ_SW_HITS=1 IRQ_EVT=00004000 IRQ_SPURIOUS=0 USE_FAULT=.../00401000(1) DRM_RENDER_TEST=PASS`.
- Nastepny krok: po potwierdzeniu wykonania USSE (`IRQ_SW_HITS=1` / `USE_FAULT=00401000(1)`) przejść do **Etapu 5a** — `ioctl SUBMIT` w `/dev/dri/renderD128` i pierwszy widoczny obraz wyrenderowany przez SGX531 na `/dev/fb0`!
