# Modul: gpu
- Etap: `boot-74ff4db9` (`b263-16f49c7`, eMMC `rw` `v32.21`): Etap 3 (`wait_event_timeout` IRQ) zweryfikowany na sprzęcie — `1024x600` spadło z ~35–44 ms do `18.4–22.5 ms` (`BAD_PIXELS=0`), `nano-home` `FRAMES=5400`, `vcodec` `JPEG_HW rc=0`. W `33bb374` wyciszono spam `pd10-extra-mmc.c`.
- Slowa kluczowe logow: mali,gpu,drm,fbdev,egl,mesa,sgx,mmsys2,c2060000,larb3,gdc,bif,irq,FAZA6,ZBBOX
- Ostatni dzialajacy punkt: `boot-74ff4db9` (`b263-16f49c7`): `STAGE6/7/8=PASS`, `TA3D_RESULT=PASS`, `FAZA5_RESULT=PASS`, `FAZA6_ZBUFFER=PASS`, `FAZA6_CUBE` `ZBBOX=128..1023,32..479` (`ZERO=61440`, `240` kafli).
- Ostatnia zmiana: `33bb374` (`pd10-extra-mmc.c` wyciszenie PIO write spam, `build-mesa.sh` winsys inject, GCC 13 `-Werror` fixy).
- Oczekiwane na urzadzeniu: po wyrównaniu macrotile `my=12` (supertile 4x4 wg stockowego `SGXAddRenderTarget`) i kompaktowaniu `2432` kafli ekranowych -> `FAZA6_CUBE_1024x600=PASS` (`ZERO=0`, `IRQ=1`).
- Nastepny krok: `/port-patch gpu,mesa`.
