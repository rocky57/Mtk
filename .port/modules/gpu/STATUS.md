# Modul: gpu
- Etap: Wdrożono Etap 1 (eMMC A/B Delta-OTA + SMB LAN OTA), Etap 2 (cross-build Mesy ARMv7 bez LLVM w CI + eMMC-only guard), Etap 3 (IRQ `wait_event_timeout`, GEM `mmap`, `BO_MMAP`/`SUBMIT_JOB`/`BO_WAIT` uAPI, winsys `sgx_winsys_pd10`) + wyciszenie `pd10-msdc-pio` + `ZBBOX` dla `FAZA6`.
- Slowa kluczowe logow: mali,gpu,drm,fbdev,egl,mesa,sgx,mmsys2,c2060000,larb3,gdc,bif,irq,FAZA6,ZBBOX
- Ostatni dzialajacy punkt: `boot-78835418` (`b254-ef52446`): `STAGE6/7/8=PASS`, `STAGE9=GPU_HYBRID`, `TA3D_RESULT=PASS`, `FAZA5_RESULT=PASS`, `FAZA6_ZBUFFER=PASS`, `FAZA6_CUBE` 90% + kolorowe `MID`.
- Ostatnia zmiana: `pd10-sgx-probe.c`, `pd10-sgx-uapi.h`, `current/payload/mesa/*` (`cross-armhf.ini`, `build-mesa.sh`, `Dockerfile.mesa`, `pd10-mesa-smoke.c`, `sgx_winsys_pd10.h/.c`), `pd10-msdc-pio.c`, `pd10-sgx-test.c`.
- Oczekiwane na urzadzeniu: spadek `sys+iowait` po wyciszeniu `pd10-msdc-pio` i `wait_event_timeout` IRQ, `PD10_CAP_MESA_WINSYS` aktywne, `ZBBOX` w `sgx-ta.txt` oraz gotowy tor eMMC + SMB Delta-OTA pod Etap 4 (`NIR->USSE` w Mesie).
- Nastepny krok: build CI (`build-pd10.yml` + `build-recovery.yml`), weryfikacja na PD10, a potem Etap 4 (backend `sgx` w Mesie).
