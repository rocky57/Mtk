# Plan kroku: vcodec (M15_* — włączenie brakującego bloku MOUT między R_DMA0_MOUT a PRZ0_ISEL)
Hipoteza: przełom w `boot-b35ac74e`! `M14_DIR_RDMA_SROT` zapalił sprzętowe flagi handshake `REQ=00020000/10000040`, które wg tablicy w `libmhalmdp.so` oznaczają dokładnie: `REQ1[28]: R_DMA0 -> R_DMA0_MOUT`, `REQ0[17]: R_DMA0_MOUT -> MOUT_ISEL`, `REQ1[6]: MOUT_ISEL -> MOUT`. `RDMA0` już wysyła piksele, ale potok zatrzymuje się na nieuruchomionym bloku `MOUT` (`mm1+0x150=0`)! Dezasemblacja `MOUT::_Config`/`_Enable` (`0x13da4..0x13f10`) i `MdpPathDisplayFromMemory::Config` (`0x1c960..0x1ca52`) daje dokładną sekwencję: `mm1+0x154=1->0` (`MOUT_CLR`), `mm1+0x10c=0` (`MOUT_ISEL=R_DMA0_MOUT`), `mm1+0x158=0x2` (`MOUT_SEL=PRZ0_ISEL`), `mm1+0x15c=0`, `mm1+0x150=1` (`MOUT_EN=1`), `mm1+0x114=0` (`PRZ0_ISEL=MOUT`).
Audyt długu technicznego (Rule 3):
- Zapisać i przywracać `mm1+0x150` (`mout_en`, obok istniejących `mout_10c`/`mout_158`/`mout_15c`), zastąpić `M14_*` czystą 4-testową macierzą `M15_*` (zachować `M1_CLK_ID`, `M4_SYSRAM_RW`, `V1_VDEC_MFV_ALIVE`, `JPEG_HW`, `FHD_CHECK`).
Zmiany (`current/payload/module/pd10-vcodec-drv.c` — `pd10_vcodec_selftest_mdp_brz`):
1. Zapisać/przywracać `mout_150 = readl(mm1 + 0x150U)` i w pętli resetu zerować/pulsować `mm1+0x150=0`, `mm1+0x154=1->0`.
2. Dla ścieżki `RDMA0` włączyć `MOUT`: `mm1+0x10c=0`, `mm1+0x158=0x2`, `mm1+0x15c=0`, `mm1+0x150=1`, `mm1+0x114=0`.
3. Uruchomić 4 niezależne testy `M15_*` (każdy od czystego resetu):
   - `M15_MOUT_PRZBYP_SROT`: `RDMA0` direct (`CFG=0`) -> `MOUT` -> `PRZ0` bypass (`0x8000`) -> `RGB_ROT0` stock DESC (`0x03f28080`, `+0x200=7`).
   - `M15_MOUT_PRZ11_SROT`: jak wyżej, z `PRZ0 1:1` (`0x3000`, `EN=1`).
   - `M15_MOUT_PRZBYP_DROT`: jak #1, z `RGB_ROT0` direct (`rot_dir=1`, `CFG=0x00008000`, `+0x200=7`).
   - `M15_MOUT_RDMA_D2`: `RDMA0` DESC 2 słowa (`CFG=0x00070080`, `nwords=2`) -> `MOUT` -> `PRZ0` bypass -> `RGB_ROT0` stock DESC (`0x03f28080`).
Weryfikacja:
- Host: `git diff --check`, `python3 current/payload/module/test-vcodec-drv.py`, `python3 current/payload/module/test-vcodec-policy.py`.
- PD10: `OK=1`, `PIX_NZ>0`, `PIX_CRC!=0` (lub nowy wektor `REQ0/REQ1` za `MOUT`/`PRZ0`) bez regresji audio/LCD/JPEG/VDEC.
