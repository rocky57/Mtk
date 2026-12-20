# Modul: gpu
- Etap: Etap 4e — `PDS DOUTU` (`0x07000305` + `DOUTU0/1/2` z `libsrv_init.so 0x162b0`) uruchamiający pierwszy 64-bitowy shader USSE `NOP.END` (`00000000/f8000080` na `VA=0x00401000`) + Kick 2 z `EDM_ADDR=0x00400000` (niezmapowane `0x00800000`) (przed testem CI + PD10)
- Slowa kluczowe logow: mali,gpu,drm,fbdev,egl,mesa,sgx,mmsys2,c2060000,larb3,gdc,bif,irq
- Ostatni dzialajacy punkt: PD10 (`/Volumes/Dane/PD10/Logs/boot-c87b0018/sgx-probe.txt`, `v32.21` / `76c694e`): pierwszy prawdziwy fetch i wykonanie `PDS HALT` z DRAM (`PDS_PC=00000000->00000004`, `BIF_4D=00008000/00000000(1)`, `DRM_RENDER_TEST=PASS`, zero zawieszenia).
- Ostatnia zmiana: zmapowano 2. stronę DMA pod `VA=0x00401000` (`PT[1]`) z instrukcją USSE `NOP.END`, umieszczono 24-bajtowy program `PDS DOUTU+HALT` na `VA=0x00400000`, a w Kick 2 przestawiono `SGX531_EDM_ADDR` na niezmapowany offset `0x00400000`.
- Oczekiwane na urzadzeniu: Kick 1 `BIF_4D=00008000/00000000(1)` z przesuniętym `PDS_PC` po `DOUTU+HALT`, Kick 2 `PROBE_FAULT=.../00800000(1)`, `POST_RST_IDLE=1`, `DRM_RENDER_TEST=PASS`.
- Nastepny krok: po potwierdzeniu czystego `DOUTU -> USSE NOP.END` przejść (już bez kabla USB przez Hot-OTA `.ko`!) do Etapu 4f — shader USSE zapisujący magiczne słowo do DRAM i podnoszący `IRQ=31` (`SW_EVENT`).
