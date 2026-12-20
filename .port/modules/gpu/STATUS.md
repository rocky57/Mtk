# Modul: gpu
- Etap: Etap 4a — włączenie podsystemu `CONFIG_DRM=m` (bez `DRM_FBDEV_EMULATION`) pod `PD10_SGX_PROBE=1`, pakowanie `drm.ko` i korekta odczytu RO `PDS_PC_BASE` (`0x0B2C`) (przed testem CI + Recovery na PD10)
- Slowa kluczowe logow: mali,gpu,drm,fbdev,egl,mesa,sgx,mmsys2,c2060000,larb3,gdc,bif,irq
- Ostatni dzialajacy punkt: Etap 3b ZALICZONY na fizycznym PD10 (`boot.log`: `STAGE3B_RAN=1`, `BIF_2LVL_OK=1`, `EVT_STAT2=00000000`, `EVT_EN=00004000`, `EVT_EN_OK=1`, `IRQ_SPURIOUS=0`, `POST_RST_IDLE=1/00000001`).
- Ostatnia zmiana: w `pd10-sgx-probe.c` zmieniono `0x0B2C` na czysty odczyt RO `SGX531_PDS_PC_BASE` (`PDS_PC_IDLE`); w `rebuild.sh` i `prepare.py` dodano opt-in `CONFIG_DRM=m` i pakowanie `/lib/pd10/drm.ko` (oraz `drm_panel_orientation_quirks.ko`, jeśli zbudowane) wyłącznie przy `PD10_SGX_PROBE=1`; w `init` ładowanie `drm` przed `pd10-sgx-probe` i raport `DRM_MODULE=LOADED/ABSENT`; zaktualizowano `test-sgx-policy.py`.
- Oczekiwane na urzadzeniu: Recovery `<= 6 291 456 B` z `DRM_MODULE=LOADED`, `PDS_PC=00000000 PDS_PC_IDLE=1` w `sgx-probe.txt` i nienaruszonym `/dev/fb0`.
- Nastepny krok: po potwierdzeniu `DRM_MODULE=LOADED` i budżetu rozmiaru przejść do Etapu 4b — budowa minimalnego modułu DRM render-node `/dev/dri/renderD128` (`pd10-sgx-drm` / adaptacja `The1TrueJoe/powervr_sgx` pod Linux 5.19) + otwarty mikrokod USSE pod OpenGL ES 2.0.
