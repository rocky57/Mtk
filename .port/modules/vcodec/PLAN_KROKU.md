# Plan kroku: vcodec (M13_* — fabryczna sekwencja RDMA0/ROTDMA0 z libmhalmdp.so + ślad MMSYS1 REQ0/REQ1)
Hipoteza: `boot-74ea6565` pokazał `LARB1` M4U=0 (czysty tryb PA, 0 faultów) oraz zmianę `RPOS` (`00040000->00000000`) w trybie deskryptorowym. Dezasemblacja fabrycznego `drivers/system_lib/libmhalmdp.so` (`RDMA_I::_Config` `0x17b94..0x17e7c`, `ROTDMA_I::_Config` `0x16e02..0x16f44`) wykazała 4 rozbieżności: (1) `RDMA0+0x18 (CFG)=0x00070080` z 3 słowami (`src_dma,0,0`) na `+0x70` (nie `0x00028080`/1 słowo), (2) dla RGB565 (`CON=0x8000f082`, bit28=0) RDMA0 nie programuje SYSRAM (`+0x384/+0x388`), (3) `RGB_ROT0` pracuje w trybie deskryptorowym z `CFG=0x03f28080` (lub `0x00f28080`), `+0x200=7` i 1 słowem `dst_dma` na `+0x70`, (4) `mm1+0x200/+0x204` to rejestry handshake `MDP_REQ0/REQ1`.
Audyt długu technicznego (Rule 3):
- Zastąpić jednorazową tabelę `M12_*` czystą macierzą `M13_*` (bez martwych sond, zachować `M1_CLK_ID`, `M4_SYSRAM_RW`, `V1_VDEC_MFV_ALIVE`, `JPEG_HW`, `FHD_CHECK` i pełny restore MMSYS1/MDP).
Zmiany (`current/payload/module/pd10-vcodec-drv.c` — `pd10_mdp_rotdma_start`, `pd10_mdp_rdma0_start`, `pd10_vcodec_selftest_mdp_brz`):
1. Rozszerzyć `pd10_mdp_rotdma_start()` o parametr `rot_cfg`, zapis `rot+0x200=7`, i opcjonalne `q78`; w `pd10_mdp_rdma0_start()` dodać `q78`, pomijać `+0x384/+0x388` przy `sysram_base==0` i zapisywać `rdma0+0x28=0` przed `EN=1`.
2. Zastąpić `M12_*` 4 niezależnymi testami z czystym resetem i logowaniem `REQ0/REQ1` (`mm1+0x200/+0x204`) oraz post-kick `RDMA_RB` (`+0x18/+0x58/+0x3c0/+0x3c8`):
   - `M13_STOCK_PRZ11`: `RDMA0 CFG=0x00070080` (3 słowa `src_dma,0,0`, `+0x78=0`, bez SYSRAM) -> `PRZ0 1:1` -> `RGB_ROT0 CFG=0x03f28080` (1 słowo `dst_dma`, `+0x200=7`, `+0x78=0`).
   - `M13_STOCK_Q78_1`: jak wyżej, z `RDMA0 +0x78=1` i `RGB_ROT0 +0x78=1`.
   - `M13_STOCK_PRZBYP`: jak `M13_STOCK_PRZ11`, z `PRZ0 bypass (0x8000)` zamiast `1:1`.
   - `M13_STOCK_SYSR_0F`: `RDMA0 CFG=0x00070080` (3 słowa, `CON=0x9000f082` bit28=1, `sbase=0xc2001000`) -> `PRZ0 1:1` -> `RGB_ROT0 CFG=0x00f28080` (1 słowo, `+0x200=7`).
Weryfikacja:
- Host: `git diff --check`, `python3 current/payload/module/test-vcodec-drv.py`, `python3 current/payload/module/test-vcodec-policy.py`.
- PD10: `PIX_NZ>0` / `ROT_WR>0` / `IPOS>0` oraz odczyt `REQ0/REQ1` wskazujący aktywne lub zablokowane połączenie MDP bez regresji audio/LCD/JPEG/VDEC.
