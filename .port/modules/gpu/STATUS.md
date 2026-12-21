# Modul: gpu
- Etap: Etap 4f-2 — poprawka kompilacji ARM (`pt_tbl[...]` zamiast `void *pt_cpu[1]`) dla shadera USSE `r0`, 6 rejestrów `SGXInitialise`, `EVT_CLEAR=0x80004000` oraz testu fetchu `USE_FAULT` (przed testem CI + szybkie OTA PD10)
- Slowa kluczowe logow: mali,gpu,drm,fbdev,egl,mesa,sgx,mmsys2,c2060000,larb3,gdc,bif,irq
- Ostatni dzialajacy punkt: PD10 (`/Volumes/Dane/PD10/Logs/boot-419485f3/sgx-probe.txt`): Etap 4f uruchomił się czysto (`PDS_PC=00000000->00000004`, `BIF_4D=00008000/00000000(1)`, `PROBE_FAULT=00800000(1)`, `DRM_RENDER_TEST=PASS`), ale `IRQ_SW_HITS=0`.
- Ostatnia zmiana: w `pd10-sgx-probe.c:928` zamieniono `pt_cpu[1] = 0U;` na `pt_tbl[pd10_sgx_bif_pt_index(PD10_SGX_USE_TEST_VA)] = 0U;`.
- Oczekiwane na urzadzeniu (przez szybkie OTA RECOVERY): `STAGE4F_USSE=1 IRQ_SW_HITS=1 IRQ_EVT=00004000 IRQ_SPURIOUS=0 USE_FAULT=.../00401000(1) DRM_RENDER_TEST=PASS`.
- Nastepny krok: po zielonym CI wgrać build bez kabla przez szybkie OTA RECOVERY (razem ze zmianą `power` NCP1851) i przeanalizować logi z SMB.
