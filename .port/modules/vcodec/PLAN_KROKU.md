# Plan kroku: vcodec (M16_* — właściwy bit PRZ0_MOUT_SEL dla RGB_ROT0 i test VDO_ROT0)
Hipoteza: przełom w `boot-2b3d49c8`! W `M15_MOUT_PRZ11_SROT` `RDMA0` zakończył pełny odczyt ramki z DRAM (`RDMA0=00230001/00000000`: `IRQ_DONE=1`, `EN=0`!), `MOUT` i `PRZ0 1:1` przepuściły piksele, a `REQ=00000100/00000024` (`PRZ0 -> PRZ0_MOUT -> VDO_ROT0_ISEL -> VDO_ROT0`) dowiodło, że `mm1+0x168 (PRZ0_MOUT_SEL)=0x01` kieruje wyjście na **`VDO_ROT0`**, a nie na `RGB_ROT0`! Dla `RGB_ROT0` właściwy bit `PRZ0_MOUT_SEL` to `0x02` lub `0x04` (albo przy `0x01` odbiorcą jest `VDO_ROT0`).
Audyt długu technicznego (Rule 3):
- Zastąpić `M15_*` 4-testową macierzą `M16_*` na działającym już froncie `RDMA0 direct -> MOUT -> PRZ0 1:1`, z pełnym resetem `vrot0` w pętli i przy sprzątaniu (zachować `M1_CLK_ID`, `M4_SYSRAM_RW`, `V1_VDEC_MFV_ALIVE`, `JPEG_HW`, `FHD_CHECK`).
Zmiany (`current/payload/module/pd10-vcodec-drv.c` — `pd10_vcodec_selftest_mdp_brz`):
1. Rozszerzyć tabelę testów o `prz_mout` (`mm1+0x168`) i flagę `use_vrot0` (`active_rot = vrot0` + reset `vrot0` przed i po pętli).
2. Zastąpić `M15_*` 4 niezależnymi testami (każdy na udowodnionym `RDMA0 direct -> MOUT -> PRZ0 1:1`):
   - `M16_PRZ_MOUT2_RGB0`: `PRZ0_MOUT_SEL=0x02` -> `RGB_ROT0` stock DESC (`0x03f28080`, `+0x200=7`).
   - `M16_PRZ_MOUT4_RGB0`: `PRZ0_MOUT_SEL=0x04` -> `RGB_ROT0` stock DESC (`0x03f28080`, `+0x200=7`).
   - `M16_PRZ_MOUT1_VDO0`: `PRZ0_MOUT_SEL=0x01` -> `VDO_ROT0` stock DESC (`0x03f28080`, `+0x200=7`).
   - `M16_PRZ_MOUT2_RGB0_D`: `PRZ0_MOUT_SEL=0x02` -> `RGB_ROT0` direct (`rot_dir=1`, `0x00008000`, `+0x200=7`).
Weryfikacja:
- Host: `git diff --check`, `python3 current/payload/module/test-vcodec-drv.py`, `python3 current/payload/module/test-vcodec-policy.py`.
- PD10: `OK=1`, `PIX_NZ>0`, `PIX_CRC!=0` (pierwsze realne sprzętowe piksele z MDP w DRAM!) bez regresji audio/LCD/JPEG/VDEC.
