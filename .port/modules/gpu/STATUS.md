# Modul: gpu
- Etap: Etap 5b wdrożony lokalnie — `DRM_IOCTL_PD10_SGX_SUBMIT` + `DRM_IOCTL_PD10_SGX_BO_READ` na `/dev/dri/renderD128` + test renderowania RGB565 w `pd10-sgx-test` (z opcją `--fb` na `/dev/fb0`)
- Slowa kluczowe logow: mali,gpu,drm,fbdev,egl,mesa,sgx,mmsys2,c2060000,larb3,gdc,bif,irq
- Ostatni dzialajacy punkt: PD10 (`boot-1f3ade36/sgx-probe.txt`): **Etap 5a przeszedł 100% czysto** — `STAGE5A_MEM=1 OUT0=deadbeef OUT1=53475831 OUT_OK=1`, `BIF_4D=00008000/00000000(1)`, `IRQ_SW_HITS=1`, `CLK_4D=00000008`.
- Ostatnia zmiana: dodano `DRM_IOCTL_PD10_SGX_SUBMIT` (zapis 1..128 słów 32-bit z USSE do GEM BO w DRM BIF MMU z pełnym resetem i przywróceniem zegarów/LARB3/GDC/MMSYS2) i `DRM_IOCTL_PD10_SGX_BO_READ` w `pd10-sgx-uapi.h`/`pd10-sgx-probe.c`, rozszerzono `pd10-sgx-test.c` o weryfikację 128 słów RGB565 + `--fb`, i dodano testy UAPI w `test-sgx-policy.py`.
- Oczekiwane na urzadzeniu: `DRM_RENDER_TEST=PASS ... SUBMIT=PASS(128/128) BIF=00008000/00000000 IRQ=1` w `sgx-probe.txt`, oraz wyświetlenie planszy GPU przez `pd10-sgx-test --fb`.
- Nastepny krok: po potwierdzeniu `SUBMIT=PASS(128/128)` na PD10 podpiąć podgląd planszy SGX531 z poziomu UI Nano Home i rozpocząć kolejkę TA/3D (Etap 5c).
