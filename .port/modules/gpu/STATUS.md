# Modul: gpu
- Etap: Etap 4f-7 wdrożony lokalnie — ustawiono prawdziwe `NOP.END` (`0xf8040140U` = `NOP 0xf8000140 | bit18 END` z `libGLESv2_mtk.so`) + odczyt `MMSYS2_MFG_IDLE` po `irq_sw_hits > 0`
- Slowa kluczowe logow: mali,gpu,drm,fbdev,egl,mesa,sgx,mmsys2,c2060000,larb3,gdc,bif,irq
- Ostatni dzialajacy punkt: PD10 (`boot-eae4b599/sgx-probe.txt`): USSE wykonało `LIMM`+`STR` (`STAGE4F_USSE=1 IRQ_SW_HITS=1 IRQ_EVT=80004000`), ale `0xf9200000` było instrukcją `WDF drc0`, więc wątek wbiegł w niezmapowane `0x004020f0` (`BIF_4D=0000d000/004020f0`, `CLK_4D=00000808`).
- Ostatnia zmiana: zmieniono `PD10_SGX_USE_NOP_END_HI` na `0xf8040140U` w `pd10-sgx-policy.h`, poprawiono pętlę oczekiwania na `IDLE_4D` w `pd10-sgx-probe.c` i zaktualizowano `test-sgx-policy.py`.
- Oczekiwane na urzadzeniu: `STAGE4F_USSE=1 IRQ_SW_HITS=1 IRQ_EVT=80004000`, czysty BIF i idle (`BIF_4D=00008000/00000000(1)`, `IDLE_4D=00000001(1)`, `CLK_4D=00000008`) oraz `USE_FAULT=0000d000/00401000(1)`.
- Nastepny krok: po potwierdzeniu czystego idle przejść do **Etapu 5a** (`DRM_IOCTL_PD10_SGX_SUBMIT` + zapis z USSE do RAM + pierwszy widoczny obraz z SGX531 na `/dev/fb0`).
