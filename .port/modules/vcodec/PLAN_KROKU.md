# Plan kroku: vcodec (M14_* — ślad kolejki RDMA0 RQ[0..3] + macierz CFG 0x70080/0x78080/0x70180 i tryb direct+stock-ROT)
Hipoteza: w `boot-a83d73d2` wszystkie 4 testy `M13_*` dały `Q=0/1` (`q_rdma=0`, `q_rot=1`, `REQ=00000000/00000000`), podczas gdy `M12_RDMA_DESC1` (`CFG=0x00028080`, `nwords=1`) dawał `Q=1/1`. Kolejka deskryptorów `RDMA0` (`+0x58` bit 0) zatkała się przed załadowaniem 3 słów i `RDMA0` w ogóle nie wystartował; brakowało wypisania zebranego już śladu `rq_tr[0..3]`.
Audyt długu technicznego (Rule 3):
- Zastąpić tabelę `M13_*` czystą 4-testową macierzą `M14_*` bez dublowania sond (zachować `M1_CLK_ID`, `M4_SYSRAM_RW`, `V1_VDEC_MFV_ALIVE`, `JPEG_HW`, `FHD_CHECK` i pełny restore).
Zmiany (`current/payload/module/pd10-vcodec-drv.c` — `pd10_vcodec_selftest_mdp_brz`):
1. W logu `VCODEC_MDP_MTX` dla RDMA0 dopisać `RQ=%x/%x/%x/%x` (`rq_tr[0..3]`) i `R40=%08x/%08x` (`rdma0+0x40`, `rdma0+0x58`).
2. Zastąpić `M13_*` 4 niezależnymi testami z czystym resetem (wszystkie ze stockowym `RGB_ROT0 CFG=0x03f28080`, 1 słowo, `+0x200=7`):
   - `M14_CFG70080_W3`: `RDMA0 CFG=0x00070080`, `nwords=3`, `q78=0` (pełny ślad `RQ[0..3]` dla `M13`).
   - `M14_CFG78080_W3`: `RDMA0 CFG=0x00078080` (`BIT(15)` włączony), `nwords=3`, `q78=0`.
   - `M14_CFG70180_W3`: `RDMA0 CFG=0x00070180` (`bits[11:8]=1`, głębokość 2), `nwords=3`, `q78=0`.
   - `M14_DIR_RDMA_SROT`: `RDMA0 CFG=0x00000000` (direct, `nwords=0`, `q78=0`) + stock `RGB_ROT0 DESC` (`0x03f28080`, `+0x200=7`).
Weryfikacja:
- Host: `git diff --check`, `python3 current/payload/module/test-vcodec-drv.py`, `python3 current/payload/module/test-vcodec-policy.py`.
- PD10: `Q=1/1` na `RDMA0` i dokładny stan `RQ[0..3]` / `REQ0/REQ1` / `PIX_NZ>0` bez regresji audio/LCD/JPEG/VDEC.
