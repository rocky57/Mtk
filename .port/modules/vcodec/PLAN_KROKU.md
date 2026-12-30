# Plan kroku: vcodec (M17_* — weryfikacja bit-exact RGB565, skalowania 2x i sprzętowej konwersji I420->RGB565 w MDP)
Hipoteza: w `boot-21b43976` `M16_PRZ_MOUT2_RGB0_D` zapisał pierwsze realne sprzętowe piksele MDP w DRAM (`OK=1 PIX_NZ=512 RDMA0_DONE=1 ROT_DONE=1 REQ=0/0 LARB1=0`). Zapis `rot+0x200=7` włączył konwerter kolorów YUV->RGB (CSC) na wejściu RGB565 (stąd CRC `f7708000` zamiast `3e310000`). W `libmhalmdp.so` (`0x16ebe`, `0xe9a2`): dla RGB->RGB `rot+0x200=0`, a dla YUV420P (`I420`)->RGB565 `RDMA0 CON=0x8569f085` (Y/U/V w `+0x340/+0x344/+0x348`) i `rot+0x200=7`.
Audyt długu technicznego (Rule 3):
- Zastąpić tabelę `M16_*` czystą 4-testową macierzą `M17_*` weryfikującą dokładne piksele (`P0=%08x`) i wszystkie 3 funkcje potrzebne wideo (`RGB565 1:1`, `skalowanie 2x`, `I420->RGB565`), po czym w kolejnym kroku wystawimy `MDP` przez ioctl i przejdziemy do dekodowania `VDEC`.
Zmiany (`current/payload/module/pd10-vcodec-drv.c` — `pd10_mdp_rotdma_start`, `pd10_mdp_rdma0_start`, `pd10_vcodec_selftest_mdp_brz`):
1. Spiąć parametry `csc_en` (`rot+0x200 = csc_en ? 7 : 0`), rozmiar wyjścia `out_w/out_h` (`16` lub `32` w `PRZ0` i `RGB_ROT0`) oraz adresy planów `u_dma/v_dma` w `RDMA0` (`+0x344/+0x348`); dopisać `P0=%08x` (pierwsze 4 bajty `dst_cpu`) do linii logu.
2. Uruchomić 4 niezależne testy `M17_*` (każdy na udowodnionej ścieżce `RDMA0 -> MOUT -> PRZ0 -> PRZ0_MOUT(2) -> RGB_ROT0 direct`):
   - `M17_RGB565_EXACT`: `16x16` RGB565 `0xf81f`, `csc=0` -> oczekiwane `PIX_NZ=512`, `P0=f81ff81f`, `PIX_CRC=3e310000`.
   - `M17_RGB565_SCALE2X`: `16x16 -> 32x32` RGB565 `0xf81f`, `csc=0` -> oczekiwane `PIX_NZ=2048`, `P0=f81ff81f`.
   - `M17_I420_WHITE`: `16x16` I420 (`Y=235,U=128,V=128`), `CON=0x8569f085`, `csc=1` -> oczekiwane `PIX_NZ=512`, `P0≈ffffffff` (biały RGB565).
   - `M17_I420_RED`: `16x16` I420 (`Y=81,U=90,V=240`), `CON=0x8569f085`, `csc=1` -> oczekiwane `PIX_NZ=512`, `P0≈f800f800` (czerwony RGB565).
Weryfikacja:
- Host: `git diff --check`, `python3 current/payload/module/test-vcodec-drv.py`, `python3 current/payload/module/test-vcodec-policy.py`.
- PD10: wszystkie 4 testy `M17_*` `OK=1` z poprawnymi wartościami `P0` bez regresji audio/LCD/JPEG/VDEC.
