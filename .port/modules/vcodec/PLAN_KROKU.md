# Plan kroku: vcodec (M19b: poprawka predykatu XR24_RED + odstęp SYSRAM pod 1024x600)

- Hipoteza (`boot-0880d80a`, `b415-13919ee`): cały tor MDP `M19` przeszedł na fizycznym PD10 (`M19_MDP_I420_2X OK=1 PIX_NZ=2048 P0=e861e861`, userspace `MDP_TEST rc=0 pix_nz=2048`, `CAPS=0x000007f3`, `M4U_FAULTS=0`), a `M19_MDP_XR24_RED` też wykonał się sprzętowo bit-exact (`RC=0 CON=8000f080 P0=f800f800`, brak zamiany R/B). `OK=0` wynika wyłącznie z błędu predykatu selftestu (`pd10-vcodec-drv.c:882-886`), który liczył niezerowe bajty (`== 512`) zamiast 16-bitowych pikseli `0xf800` (młodszy bajt `0xf800` to `0x00`, więc niezerowych bajtów jest dokładnie `256`).
- Zakres: `current/payload/module/pd10-vcodec-drv.c` (`pd10_mdp_rotdma_start`, `pd10_vcodec_selftest_mdp_brz`), `current/payload/module/test-vcodec-drv.py`.
- Zmiana:
  1. W `pd10_vcodec_selftest_mdp_brz()` dla `M19_MDP_XR24_RED` zliczać 16-bitowe piksele `((u16 *)dst_cpu)[i] == 0xf800U` w zakresie `0..255` i ustawiać `OK = (rc == 0 && pix_nz == 256U && (p0 & 0xffffU) == 0xf800U)`.
  2. W `pd10_mdp_rotdma_start()` przesunąć `ROT SYSRAM UV` (`+0x380/+0x388`) z `0xc2004200` na `0xc200c000` (32 KiB bezpiecznego odstępu dla linii `Y/RGB` przy `1024x600` = `2048 B/linia` z `pd10_mdp_blit_phys`).
  3. W `test-vcodec-drv.py` dodać asercję na 16-bitowy predykat `M19_MDP_XR24_RED` (`pix_nz == 256U`) i brak regresji `MDP_BLIT`.
- Dług techniczny (Reguła 3): domyka jedyny fałszywy `OK=0` w selfteście `M19` oraz zabezpiecza bufor SYSRAM `RGB_ROT0` pod pełnoekranowe klatki `1024x600` (DRM KMS `XR24 -> RGB565` i przyszły tor wideo YouTube/HA).
- Kryterium sukcesu: `M19_MDP_I420_2X OK=1`, `M19_MDP_XR24_RED OK=1 CON=8000f080 PIX_NZ=256 P0=f800f800`, `MDP_TEST rc=0`, `test-vcodec-drv.py` PASS i poprawne pełnoekranowe blity `1024x600` z `pd10_mdp_blit_phys()`.
