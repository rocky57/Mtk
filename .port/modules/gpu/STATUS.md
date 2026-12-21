# Modul: gpu
- Etap: Etap 4f-6 wdrożony lokalnie — ustawiono bit `END` (`0xf9200000U`, `NOP.NOSCHED.END` z `libsrv_init.so 0x029b8`) w `PD10_SGX_USE_NOP_END_HI`
- Slowa kluczowe logow: mali,gpu,drm,fbdev,egl,mesa,sgx,mmsys2,c2060000,larb3,gdc,bif,irq
- Ostatni dzialajacy punkt: PD10 (`boot-8e718d43/sgx-probe.txt`): **USSE wykonało shader i wygenerowało sprzętowe przerwanie IRQ #31** (`STAGE4F_USSE=1 IRQ_SW_HITS=1 IRQ_EVT=80004000`), po czym z powodu braku bitu `END` w `0xf8000080` wbiegło w wyzerowaną pamięć (`BIF_4D=0000d000/004080e0`, `IDLE_4D=0`, `CLK_4D=00000808`).
- Ostatnia zmiana: zmieniono `PD10_SGX_USE_NOP_END_HI` z `0xf8000080U` na `0xf9200000U` w `pd10-sgx-policy.h` + zaktualizowano `test-sgx-policy.py`.
- Oczekiwane na urzadzeniu: `STAGE4F_USSE=1 IRQ_SW_HITS=1 IRQ_EVT=80004000`, czysty BIF i powrót do idle (`BIF_4D=00008000/00000000(1)`, `IDLE_4D=00000001(1)`, `CLK_4D=00000008`) oraz `USE_FAULT=0000d000/00401000(1)`.
- Nastepny krok: po potwierdzeniu czystego idle przejść do **Etapu 5a** (`DRM_IOCTL_PD10_SGX_SUBMIT` + zapis z USSE do RAM + pierwszy widoczny obraz z SGX531 na `/dev/fb0`).
