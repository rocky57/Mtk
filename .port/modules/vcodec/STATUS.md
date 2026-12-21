# Modul: vcodec
- Etap: Etap 1b wdrożony lokalnie — brakujący zegar `MM10_VBUF=64` w `clk-mt6575-pd10.c` + opt-in moduł read-only `pd10-vcodec-probe.c` (`PD10_VCODEC_PROBE=1`) dla `0xC208400C/10`, `0xC2085078` i `LARB2` (przed CI + OTA PD10)
- Slowa kluczowe logow: vcodec,vdec,venc,mfv,m4u,larb2,c2084000,c2085000,mm10,irq
- Ostatni dzialajacy punkt: PD10 (`boot-a605b871`): Etap 1a (`clk-mt6575-pd10` z bramkami `65..70, 134`) przeszedł czysto (`BIND_clock=BOUND:pd10-mt6575-clk`, zero regresji).
- Ostatnia zmiana: dodano zegar `64` (`mt6575-pd10-vbuf`, `g[34]`), moduł read-only `pd10-vcodec-probe.c` + wpis w `Makefile`/`drivers.json`/`prepare.py`, węzeł DT `#ifdef PD10_VCODEC_PROBE` w `unified.dts`, ładowanie i zrzut `vcodec-probe.txt` w `init` + upload SMB w `smb-upload.h` oraz test `test-vcodec-policy.py`.
- Oczekiwane na urzadzeniu: `vcodec-probe.txt` na udziale SMB z `CLK_OK=1`, poprawnymi odczytami `VDEC_0C`/`VDEC_10`/`VENC_78`/`LARB2_*` i `IRQ` bez zawieszenia magistrali.
- Nastepny krok: po potwierdzeniu odczytów MMIO w `vcodec-probe.txt` przejść do Etapu 2 (weryfikacja rejestracji `IRQ` 81/82 bez spurious + projekt lekkiego M4U/LARB2).
