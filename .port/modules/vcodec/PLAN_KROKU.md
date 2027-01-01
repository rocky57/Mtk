# Plan kroku: vcodec (MT6575 VDEC H.264, Linux 5.19)

- **Hipoteza**: Obecnie `pd10-vcodec` obsługuje wyłącznie MDP (sprzętową konwersję YUV→RGB565 i skalowanie), a dekodowanie H.264 wykonuje CPU (FFmpeg). Sprzętowy blok VDEC na MT6575 odciąży CPU i otworzy drogę do płynnego 720p/1080p.
- **Zakres**: `current/payload/module/pd10-vcodec.c`, `current/payload/media/pd10-vcodec-engine.h`.
- **Krok 1 (zegary + sonda MMIO VDEC)**:
  1. Zmapować w `pd10-vcodec` bazę MMIO VDEC MT6575 oraz włączyć jego bramki zegara w `MMSYS2_CG` (`MM2`).
  2. Dodać bezpieczną sondę odczytu rejestrów statusu/wersji VDEC w `vcodec-probe.txt` (bez ruszania działającego toru MDP).
- **Weryfikacja**: na PD10 w `vcodec-probe.txt` i `kernel-boot.log` potwierdzony aktywny zegar VDEC i niezerowe rejestry sprzętowe VDEC.
