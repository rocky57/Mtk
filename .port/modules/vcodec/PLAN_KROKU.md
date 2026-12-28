# Plan 1 kroku: vcodec (MDP BRZ + ROTDMA0 — prawdziwy zapis pikseli z JPG_DEC do RAM)
- Hipoteza: W `boot-2b684605/vcodec-probe.txt` cały dotychczasowy etap 4/5 przeszedł w 100%: `MTX=1/1/1/1/1/1`, `JPEG_HW rc=0 int=0x00000001 sta=0x98011000 mcu=1`, `FHD_CHECK rc=0`. Na MT6575 sam blok `JPG_DEC` nie zapisuje pikseli do RAM — jego wyjście IDCT idzie przez FIFO do potoku **MDP (`BRZ` -> `ROTDMA0/RGB_ROT0`)** (dlatego dotąd używaliśmy `IDCT_SKIP1/2=0xffffffff` bez odbiornika). Dopóki nie zepniemy `JPG_DEC -> BRZ -> ROTDMA0` (zapis RGB565/YUV do bufora DMA w RAM), `pd10-media` nie ma jeszcze skąd pobrać zdekodowanych pikseli z HW i nadal musi używać CPU (`libjpeg`).
- Zakres: `current/payload/module/pd10-vcodec-drv.c` (oraz DTS `mt6575` — sprawdzenie baz MMIO/zegarów `BRZ` i `ROTDMA0` w MMSYS1).
- Plan (macierz 1 boot — bring-up ścieżki wyjściowej `JPG_DEC -> BRZ -> ROTDMA0`):
  1. Dodać mapowanie MMIO + zegary MMSYS1 dla `BRZ` (`0xc2088000` / wg stock MT6575) oraz `ROTDMA0`/`RGB_ROT0` i zweryfikować w 1 boocie (`VCODEC_MDP_MTX`):
     - `M1_CLK_ID`: odczyt rejestrów status/cfg `BRZ` i `ROTDMA0` po włączeniu zegarów MMSYS1.
     - `M2_JPG_BRZ_DMA`: uruchomienie `JPG_DEC` z wyłączonym `IDCT_SKIP` (`RANGE_EN=0`, `IDCT_SKIP=0`) i podpiętym `BRZ -> ROTDMA0` do bufora DMA 16x16 RGB565/YUV w RAM, sprawdzenie `INT=1`, `TMO=0` oraz niezerowych pikseli (`PIX_CRC != 0`, `PIX_NZ > 0`) w buforze wyjściowym.
- Weryfikacja (host): `test-vcodec-policy.py`, `test-vcodec-drv.py`, `git diff --check`.
- Weryfikacja (PD10): `vcodec-probe.txt` -> `M2_JPG_BRZ_DMA OK=1 PIX_NZ>0` (pierwszy sprzętowo zdekodowany obrazek z VCODEC w RAM — dopiero wtedy podpinamy `pd10-media` / `pd10-photo.h`).
