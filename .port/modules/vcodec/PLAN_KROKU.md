# Plan kroku: vcodec (M9 — przełom RDMA0_DIR RPOS=00040000 -> odblokowanie PRZ0/RGBROT0 do PIX_NZ>0)
Cel: przepchnąć realne piksele z `RDMA0` (`RPOS=00040000`) i `JPG->BRZ` przez `PRZ0` do `RGBROT0` w RAM (`IPOS>0`, `ROT_WR>0`, `PIX_NZ>0`, `PIX_CRC!=0`) bez dotykania `LARB3`/`AUDIO_SRAM`.
Dowód z `boot-09603650` (`M8_*`):
- `HardReset+WarmReset` zadziałał w 100%: każdy test miał czyste `Q=1`.
- **Przełom:** w `M8_RDMA0_DIR_R0` `RDMA0` realnie wczytał 4 linie z RAM (`RPOS=00040000`), po czym zatrzymał się na backpressure z `PRZ0` (`PRZ0=00000000`, `IPOS=00000000`, bo `PRZ0` było w bypassie z `prz0+0x04=0`).
- W `M8_RDMA0_1W_1TO1` `PRZ0` było aktywne (`PRZ0=00000002`), ale `RDMA0` w `DESC_MODE` stało na `RPOS=00000000`. Nie przetestowaliśmy jeszcze kombinacji **`RDMA0_DIR` + aktywne `PRZ0` (1:1 lub bypass z `EN=1`)** ani `JPG->BRZ` z aktywnym `PRZ0` 1:1.
Zmiany w `current/payload/module/pd10-vcodec-drv.c` (1 boot, `M9_*`):
- Macierz 10 niezależnych testów na bazie działającego `RDMA0_DIR` (`CFG=0`) i `JPG->BRZ`, każdy z pełnym `HardReset+WarmReset` i logiem `RPOS`/`IPOS`/`PRZ0`/`ROT_WR`/`PIX_NZ`:
  1. `M9_RDIR_1TO1_R0DIR`: `RDMA0(DIR) -> PRZ0(1:1, EN=1) -> RGBROT0(DIR)`
  2. `M9_RDIR_1TO1_R0Q`: `RDMA0(DIR) -> PRZ0(1:1, EN=1) -> RGBROT0(Q=1)`
  3. `M9_RDIR_BYPEN_R0DIR` i `M9_RDIR_BYPEN_R0Q`: `RDMA0(DIR) -> PRZ0(0x8000 + EN=1) -> RGBROT0(DIR / Q=1)`
  4. `M9_RDIR_BYP_R0Q`: `RDMA0(DIR) -> PRZ0(0x8000, EN=0) -> RGBROT0(Q=1)`
  5. `M9_RDIR_M01_I0`, `M9_RDIR_M02_I0`, `M9_RDIR_M04_I1`, `M9_RDIR_M04_I2`: sweep `RDMA0_MOUT_SEL` (`0x01`/`0x02`/`0x04`) i `RGBROT0_ISEL` (`0`/`1`/`2`) z `PRZ0(1:1)` + `RGBROT0(DIR)`.
  6. `M9_JPG_BRZ_1TO1_R0DIR`: `JPG_DEC -> BRZ(B2) -> PRZ0(1:1, ISEL=1) -> RGBROT0(DIR)`.
- Audyt długu: po uzyskaniu `PIX_NZ>0` w kolejnym kroku zastąpić `udelay(200/500)` sprzętowym IRQ i wyłączyć domyślny `selftest=0`.
- Bezpieczeństwo: wyłącznie dolne 32 KiB MDP SYSRAM (`0xc2000000..0xc2007fff`), 0 zapisów do `LARB3`/`AUDIO_SRAM`, pełny save/restore `MMSYS1`.
Sukces: `RPOS>00040000` oraz `IPOS>0`, `ROT_WR>0`, `PIX_NZ>0`, `PIX_CRC!=0` przy `JPEG_HW rc=0`, `V1_VDEC_MFV_ALIVE OK=1`, `FHD_CHECK rc=0`.
