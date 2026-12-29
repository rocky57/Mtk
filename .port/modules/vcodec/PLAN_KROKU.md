# Plan 1 kroku: vcodec (MDP SYSRAM 0xc2000000, BRZ_MOUT +0x228, RGB_ROT0_SEL +0x128 i pełna konfiguracja ROT0)
- Hipoteza: W `boot-dc65dd55/vcodec-probe.txt` oba bloki są już żywe (`BRZ=00000001/00000005`, `ROT0=00000000/00000000/00000001/047bb000`, `V1_VDEC_MFV_ALIVE OK=1 RST_CLR=1`), ale `DEC=0`/`PIX_NZ=0`, bo z disasmu stockowego `drivers/system_lib/libmhalmdp.so` (`BRZ::_Config`, `RGBROT0::_ConfigPre`, `ROTDMA_I::_Config`, `MdpSysram_Remap`) brakowało 4 kluczowych elementów:
  1. `BRZ_MOUT_EN` to `MMSYS1_CFG+0x228` (nie `+0x220`!) oraz `BRZ` wymaga buforów Y/U/V w MDP SYSRAM (`0xc2000000..0xc202ffff`, poniżej `AUDIO_SRAM_PA=0xc2038000`) w `+0x14/+0x18/+0x1c`, `+0x08=3`, `+0x10` (format), `+0x20=8`.
  2. `RGB_ROT0` wymaga wejścia muxa `MMSYS1_CFG+0x128` (`RGB_ROT0_SEL`), którego w ogóle nie ustawialiśmy.
  3. `RGB_ROT0` wymaga własnego bufora liniowego w MDP SYSRAM (`+0x308/+0x310`, `+0x380/+0x388`) oraz rejestrów sterujących `ROTDMA_I::_Config`: `+0x00=0x330000`, `+0x08=0x33`, `+0x18=0x00028080`, `+0x20=0`, `+0x200=0`, `+0x300=0`, `+0x368` (format RGB565 + bit31), `+0x36c=0x0100000f`, `+0x370/+0x374`.
- Zakres: `current/payload/module/pd10-vcodec-drv.c` (`pd10_vcodec_selftest_mdp_brz`). Zero ingerencji w `AUDIO_SRAM_PA=0xc2038000..0xc203f7ff` (używamy wyłącznie `0xc2000000..0xc2007fff`).
- Plan (niezależna macierz w 1 boocie, pełny save/restore `MMSYS1+0x128/+0x228` i reset `JPG/BRZ/ROT0`):
  1. Dodać konfigurację `BRZ` (`+0x08=3`, `+0x10`, `+0x14/+0x18/+0x1c` w SYSRAM `0xc2000000..0xc2001fff`, `+0x20=8`) oraz `MMSYS1+0x228` (`BRZ_MOUT_EN` zamiast `+0x220`).
  2. Dodać pełną konfigurację `RGB_ROT0` ze stockowego `ROTDMA_I::_Config` (`+0x08`, `+0x18`, `+0x20`, `+0x200`, `+0x300`, SYSRAM `+0x308/+0x310=0xc2004000`, `+0x368`, `+0x36c`, `+0x370/+0x374`).
  3. Przetestować niezależnie warianty muxa `MMSYS1+0x128` (`RGB_ROT0_SEL = 0, 1, 2, 3`) przy `BRZ_MOUT_EN (+0x228) = 1..0xf` (z czystym resetem i wyzerowanym buforem DMA między próbami) i zalogować dla każdego: `SEL`, `MOUT228`, `DEC`, `PIX_NZ`, `PIX_CRC`, `BRZ_STA`, `ROT0_IRQ/CON/EN`.
  4. Zachować `M1_CLK_ID` oraz `V1_VDEC_MFV_ALIVE` jako testy regresyjne.
- Weryfikacja (host): `python3 current/payload/module/test-vcodec-policy.py`, `python3 current/payload/module/test-vcodec-drv.py`, `git diff --check`.
- Weryfikacja (PD10): `vcodec-probe.txt` -> wariant `M2_JPG_BRZ_DMA` daje `DEC=1` i `PIX_NZ>0` (pierwsze sprzętowe piksele z toru MDP w RAM bez błędu LARB/audio).
