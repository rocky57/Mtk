# SGX531 Fact Sheet (PD10 / MT6575)

Dokument zbiera **zweryfikowane w repozytorium** fakty o rdzeniu **PowerVR SGX531** na tablecie PD10 (`yecon75_tb_ics`, MediaTek MT6575, Linux 5.19 ARMv7) i porównuje je z rodziną USSE (`SGX530` / `SGX545`) z `The1TrueJoe/powervr_sgx` (`ec4f94e`).

Wszystkie wartości oznaczone jako *potwierdzone* pochodzą bezpośrednio z:
- [pd10-sgx-policy.h](file:///Users/admin/git/Mtk/current/payload/module/pd10-sgx-policy.h)
- [pd10-sgx-stage6.h](file:///Users/admin/git/Mtk/current/payload/module/pd10-sgx-stage6.h)
- [pd10-sgx-probe.c](file:///Users/admin/git/Mtk/current/payload/module/pd10-sgx-probe.c)
- [sgx-ta.h](file:///Users/admin/git/Mtk/current/payload/gpu/sgx-ta.h)
- [SGX531-FRAME.md](file:///Users/admin/git/Mtk/docs/SGX531-FRAME.md) i [SGX531-OPEN-STACK-PLAN.md](file:///Users/admin/git/Mtk/docs/SGX531-OPEN-STACK-PLAN.md)

Nie zawiera zgadywanych rejestrów z `SGX545`/`SGX530`.

---

## 1. Identyfikacja rdzenia i platformy

| Cecha | PD10 SGX531 | SGX530 (powervr_sgx) | SGX545 (powervr_sgx) |
| --- | --- | --- | --- |
| `CORE_ID` | `0x01160000` | rodzina SGX530 | rodzina SGX545 |
| `CORE_REV` | `0x00010100` (rev 1.1.0) | zależny od SoC | zależny od SoC |
| Rodzina ISA | **USSE** (instrukcje 64-bit `(lo, hi)`) | USSE (64-bit) | USSE / USSE2 |
| Przestrzeń BIF VA | **28-bit** (`0x00400000..0x0effffff`, okno `0x0ec00000`) | 28-bit | 32-bit / różny układ |
| Indeks PD / PT | PD: `(va >> 22) & 0x3f`, PT: `(va >> 12) & 0x3ff` | zależny | zależny |
| Max BO w probe | `4 MiB` (`PD10_SGX_BO_MAX_SIZE`) | — | — |
| Bridge / MMU platformy | `MMSYS2_CONFG` + `SMI_LARB3` (M4U bypass bit 0 = 0) + `MFG_GDC` | brak (OMAP/AM335x) | `gma500` (x86) |
| Status w tym repo | Stage 1–9 (`BAD_PIXELS=0` na Stage 6–8), `sgx_ta` w trakcie bring-upu | init + ID, pierwsza klatka WIP | główny działający rdzeń upstream |

## 2. Zegary, reset i inicjalizacja (zweryfikowane na PD10)

| Parametr / rejestr | Wartość / reguła | Źródło |
| --- | --- | --- |
| `MMSYS2_CONFG + 0x400` | bit 2 (`MFG` bridge gate) musi być ustawiony | `pd10-sgx-policy.h` |
| `MMSYS2_CONFG + 0x504` | bity `[2:0]` (`MFG_CORE_CK_SEL`): `0x4` lub `0x6` | `pd10-sgx-policy.h` |
| `MMSYS2_CONFG + 0x518` | bit 0 = MFG idle | `pd10-sgx-policy.h` |
| `APMIXED_MFG_CK_EN` | `0xc000706c`, bity `[11:10]` (`0x0c00`) | `pd10-sgx-probe.c` |
| `SMI_LARB3 + 0x200` | bit 0 = 0 (M4U bypass dla portu G3D/MFG) | `pd10-sgx-policy.h` |
| `LARB3_OSTD_EN` / `BWL_EN` | `0x01010101` / `0x00000001` | `pd10-sgx-policy.h` |
| `GDC_MODE_E2` | `1` | `pd10-sgx-policy.h` |
| `SOFT_RESET_ALL` | `0x0003ffff` | `pd10-sgx-policy.h` |
| `SOFT_RESET_BIF_UP` | `0x0003fffe` (najpierw zwolnij BIF) | `pvrsrvkm.ko 0x17cd4` |
| `MNE_SYSCACHE_BYP` | `0x00008180` | `pvrsrvkm.ko 0x17e0c` |
| `CLKGATECTL_RUN` | `0x00055555` (`CLKGATESTATUS`: `0x00000000` → `0x00187fff`) | `pd10-sgx-policy.h` |
| `CLKGATECTL2_RUN` | `0x00001555` (14-bit) | `pd10-sgx-policy.h` |
| `CLKGATECTL_AUTO` / `2_AUTO` | `0x000aaa6a` / `0x00002aaa` | `libsrv_init.so 0x1778/177c` |

## 3. Mapa zweryfikowanych rejestrów `EUR_CR_*` (SGX531)

| Offset | Nazwa | Rola / wartość w probe |
| --- | --- | --- |
| `0x0200` | `EUR_CR_TA_KICK` | Start VDM/TA |
| `0x0204` | `EUR_CR_TE_AA` | `0` (single sample) |
| `0x0208` | `EUR_CR_TE_MTILE1` | `0x80402003` (64x64, `mx=1`) |
| `0x020c` | `EUR_CR_TE_MTILE2` | `0x00402003` (64x64, `my=1`) |
| `0x0210` | `EUR_CR_TE_SCREEN` | `((rows-1)<<12) \| (cols-1)` (`0x3003` dla 64x64) |
| `0x0214` | `EUR_CR_TE_MTILE` | `mx*my` (`1` dla 64x64) |
| `0x0218` | `EUR_CR_TE_PSG` | `0x00400000` (`COMPLETEONTERMINATE`) |
| `0x021c` | `EUR_CR_TE_PSGREGION_BASE` | VA nagłówków regionów TE (`bo_va + 0x1d000`) |
| `0x0220` | `EUR_CR_TE_TPC_BASE` | VA tablicy TPC (`bo_va + 0x1e000`) |
| `0x0224` | `EUR_CR_TE_TPCCONTROL_CLEAR` | `0x80000000` |
| `0x0238` | `EUR_CR_VDM_CTRL_STREAM_BASE` | `bo_va + 0x10100` (`TA_STREAM`) |
| `0x023c` | `EUR_CR_MTE_CTRL` | `0x000000a2` |
| `0x0400` | `EUR_CR_ISP_CTL` | Sterowanie ISP |
| `0x0404` | `EUR_CR_ISP_RENDER` | `0` = PB render, `3` = transfer |
| `0x0408` | `EUR_CR_ISP_RGN_BASE` | VA nagłówków regionów |
| `0x0428` | `EUR_CR_3D_KICK` | Start ISP/TSP/PBE |
| `0x04bc` | `EUR_CR_ISP_BGOBJ` | Włączenie obiektu tła |
| `0x04c4` | `EUR_CR_ISP_BGOBJ_ADDR` | VA obiektu tła |
| `0x04e8` | `EUR_CR_MNE_CTRL` | `0x00000100` |
| `0x0600` | `EUR_CR_DPM_3D_PAGE_TABLE_BASE` | `bo_va` |
| `0x0604` | `EUR_CR_DPM_3D_FREE_LIST` | `(last<<16) \| first` |
| `0x0618` | `EUR_CR_DPM_TA_ALLOC_PAGE_TABLE_BASE` | `bo_va` |
| `0x061c` | `EUR_CR_DPM_TA_ALLOC_FREE_LIST` | `(last<<16) \| first` |
| `0x0620` | `EUR_CR_DPM_TA_PAGE_THRESHOLD` | `pages - 477` (`768 - 477 = 291`) |
| `0x0628` | `EUR_CR_DPM_TA_GLOBAL_LIST` | `pages + 16` (`784`) |
| `0x062c` | `EUR_CR_DPM_STATE_TABLE_BASE` | `bo_va + 0x1b000` |
| `0x0634` | `EUR_CR_DPM_CONTROL_TABLE_BASE` | `bo_va + 0x1c000` |
| `0x0648` | `EUR_CR_DPM_TA_ALLOC` (previous) | `(last-1) << 16` |
| `0x064c` | `EUR_CR_DPM_3D` (previous) | `(last-1) << 16` |
| `0x0a08` | `EUR_CR_USE_INVAL` | Invalidate cache USSE |
| `0x0a58` | `EUR_CR_DMS_CTRL` | `0x2204f00f` (uwaga: w ścieżce direct-3D = `0`) |
| `0x0a5c` | `EUR_CR_PIX_EVT_ADDR` | Offset PDS pixel-event |
| `0x0a64` | `EUR_CR_PIX_EVT_CFG` | `0x00004ffe` |
| `0x0a70` | `EUR_CR_EDM_CTRL` | `0x00013c01` |
| `0x0a74` | `EUR_CR_DMS_G1` | `0x00208200` |
| `0x0ac0` | `EUR_CR_EVENT_KICK2` | Trigger Event DM |
| `0x0ad0` | `EUR_CR_PDS_INV0` | Invalidate PDS (strona TA) |
| `0x0ad4` | `EUR_CR_PDS_INV1` | Invalidate PDS (strona 3D) |
| `0x0b2c` | `EUR_CR_PDS_PC_BASE` | RO debug PC |
| `0x0b30` | `EUR_CR_PDS_INV_CSC` | `0x00000100` |
| `0x0c90` | `EUR_CR_BIF_TA_REQ_BASE` | Baza stron DPM dla TA |
| `0x0cac` | `EUR_CR_BIF_3D_REQ_BASE` | Baza stron dla 3D |
| `0x0cb0` | `EUR_CR_BIF_ZLS_REQ_BASE` | Baza stron dla ZLS |

> Uwaga do `PDS_INV_CSC`: w `pd10-sgx-policy.h` jest makro `PD10_SGX_PDS_INV_CSC = 0x00000100U` (wartość), a w `pd10-sgx-probe.c` offset rejestru `SGX531_PDS_INV = 0x0B30`.

## 4. Maski zdarzeń (`EVENT_STATUS` / `EVENT_STATUS2` / `BIF`)

| Maska | Wartość | Znaczenie |
| --- | --- | --- |
| `EVT_TA_TERMINATE` | `0x00001000` | Zakończenie strumienia TA |
| `EVT_TA_FINISHED` | `0x00002000` | TA zakończony |
| `EVT_SW_EVENT` | `0x00004000` | Zdarzenie programowe (EDM/USSE `STR`) |
| `EVT_PBE_END` | `0x00040000` | Koniec zapisu PBE (`PIXELBE_END_RENDER`) |
| `EVT_ISP_TILE` | `0x00800000` | Koniec kafla ISP |
| `EVT_CLEAR_SW` | `0x80004000` | `MASTER_IRQ \| SW_EVENT` |
| `EVT2_TRIG_3D` | `0x00000008` | `TRIG_3D` w `EVENT_STATUS2` |
| `EVT2_TRIG_TA` | `0x00000010` | `TRIG_TA` w `EVENT_STATUS2` |
| `BIF_FAULT_MASK` | `0x00003fff` | Błędy strony / magistrali BIF |
| `BIF_PF_N_RW` | `0x00004000` | Kierunek błędu strony |
| `BIF_VA_MASK` | `0x0ffff000` | Adres VA błędu strony (28-bit) |

## 5. Układ PDS i USSE na SGX531 (PD10)

### 5.1 PDS (`pd10_sgx_pds_word`)
- Słowa danych są **przeplatane parami** między bankami `DS0` i `DS1`:
  `word_index(bank, reg) = (reg // 2) * 4 + bank * 2 + (reg % 2)`.
- Instrukcje PDS używają liniowych offsetów (bez przeplatania).
- Wyjście bazowe `EUR_CR_PDS_EXEC_BASE` wymaga wyrównania maską `0x0ff00000` (stąd naprawa `pds_base`/`pds_va` w `sgx_ta`).
- Zweryfikowane instrukcje 32-bit:
  - `DOUTU(ds0_pair, ds1_reg)`: `0x07000305 | (ds0_pair << 18)` (np. `0x07000305`, `0x07040305`, `0x07080305`).
  - `DOUTI`: `0x07040002` (transfer tekstury z `libsrv_um.so 0x22450`).
  - `DOUTT`: `0x07080384` (transfer tekstury z `libsrv_um.so 0x22450`).
  - `HALT`: `0xaf000000`.
  - `AND src1, ds1[w], ds1[0x30]`: `0xcf000070 | (src1 << 16) | ((w * 2) << 9)`.
  - `TSTZ ds1[0x30], p0`: `0x8700c100`.
  - `BRA p0, target_idx`: `0x90000000 | (target_idx & 0xfff)`.

### 5.2 USSE (instrukcje 64-bit `(lo, hi)`)
- **LIMM**:
  - `lo = ((reg & 0x7f) << 21) | (imm32 & 0x001fffff)`
  - `hi = 0xfc200000 | (((imm32 >> 26) & 0x3f) << 12) | (((imm32 >> 21) & 0x1f) << 4)`
  - Warianty flag w `hi`:
    - zwykły rejestr `rN`: `| 0x00800000`
    - wyjście `o0` z `[skipinv end]`: `| 0x00840001`
- **ST `[rBase + off*4], rData`**:
  - `lo = 0x80000000 | ((base & 0x7f) << 14) | ((off & 0x7f) << 7) | (data & 0x7f)`
  - `hi = 0xf02a0000`
- **STR `[0x012C], r0`** (SW event): `(0x2000004b, 0xfe290000)`
- **IDF drc0**: `(0x00000000, 0xf8200000)`
- **WDF drc0**: `(0x00000000, 0xf9200000)`
- **NOP [end]**: `(0x00000000, 0xf8040140)`
- **PTOFF [end]**: `(0x00000000, 0xf8348000)`
- **EMITPIX1**: `(0x04210280, 0xfb200000)`
- **EMITPIX2 [end]**:
  - BGRA8888: `(0x01218380, 0xfb240040)`
  - RGB565 (eksperymentalne): `(0x00218380 | (3 << 22), 0xfb240040)`
- **SOP2 blend `o0, r0, o0`**: `(0x10000000, 0x80848add)`
- **OR `o0, pa0, pa0`** (texture passthrough): `(0xa0000000, 0x50841009)`
- **Vertex shaders (`sgx-ta.h`, `libGLESv2_mtk.so 3701c/36b64/37088`)**:
  - `vs_pos_only`: `MOV o0, pa0 (repeat 4)` + `EMIT` = `[0xa0000000, 0x28a13001, 0xa0200000, 0xfb275000]`
  - `vs_flush`: `NOP [end]` = `[0x00000000, 0xf8040140]`
  - `vs_end`: `MOV o0, pa0 (repeat 2)` + `EMIT` = `[0xa0000000, 0x28a11001, 0xa0200100, 0xfb2f4000]`
  - `vs_state`: `MOV o0, pa0 (repeat 11)` + `EMIT` = `[0xa0000000, 0x28a1a001, 0xa0200580, 0xfb2f4000]`

### 5.3 Współrzędne ekranowe i PBE
- `pd10_sgx_xy(x, y) = ((0x4000 + 16 * x) << 16) | (0x4000 + 16 * y)` (fixed-point 1/16 px z biasem `0x4000`).
- `pitch = (w - 1) >> 1` (dla parzystej szerokości).
- `extent = ((h - 1) << 12) | (w - 1)`.
- `last_tile = ((cols - 1) << 16) | (rows - 1)`.
- Pusty kafel w nagłówku regionu: bit `0x40000000` (`EURASIA_REGIONHEADER0_EMPTY`, `libsrv_um.so 0x1ba58`).

## 6. Rzeczy do zweryfikowania lokalnie (braki przed Fazą 2/3)

1. Liczba rdzeni USSE / potoków / rozmiar pamięci tekstur — potwierdzić względem `/Users/admin/Downloads/sgx531defs.h` (plik nie jest w tym workspace).
2. Pełna tablica kodowań ALU/TEX/BR dla `NIR → USSE` — wzorować na MIT `tools/isa/asm.py` i `docs/ISA.md` z `The1TrueJoe/powervr_sgx` (`ec4f94e`).
3. Sprzętowy wynik `sgx_ta` (`TA_SUBMIT=PASS`, `TA_IRQ=1`, brak `BIF=0000c002/0001f000`) — nadal wymaga buildu ARM i uruchomienia na PD10.
4. `PD10_RGB565_OUT` / `PD10_RGB565_IN` / `PD10_LINEAR` w `pd10_scene_build()` — oznaczone jako eksperymentalne do readbacku na PD10.
