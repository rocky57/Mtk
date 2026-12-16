# PD10 / MT6575 — Plan wczesnego uruchomienia GPU (PowerVR SGX531) na Linux 5.19

Dokument scala ustalenia z trzech źródeł:
1. **BSP MT6575 (GPL Linux 3.0.13):** [`Demeterp/w732_kernel_src`](https://github.com/Demeterp/w732_kernel_src/tree/7fc283d1e0b00d51748c824ed7f311609211d8fe/mediatek/platform/mt6575/kernel/drivers/gpu/pvr) (`sgx531defs.h`, `sysconfig.h`, `sysconfig.c`, `sysutils_linux.c`, `sgxfeaturedefs.h`, `sgxerrata.h`).
2. **Otwarty stos DRM + mikrokod + Mesa:** [`The1TrueJoe/powervr_sgx`](https://github.com/The1TrueJoe/powervr_sgx) (`drm/powervr_sgx/pvrsgx_core.c`, `pvrsgx_of.c`, `docs/porting/kernel.md`, `docs/porting/cores/sgx530.md`).
3. **Bieżące źródła PD10 (Linux 5.19):** [`rocky57/Mtk`](https://github.com/rocky57/Mtk) (`module/clk-mt6575-pd10.c`, `fixture/pd10-graphics-clocks.dtsi`, `g2d/pd10-g2d-v30.c`, `gpu/drivers.json`, `docs/GPU-AUDIT-v32.6.md`).

---

## Fakty sprzętowe SGX531 na MT6575 (z BSP i audytu)

| Parametr | Wartość (MT6575 BSP) | Uwagi dla Linux 5.19 |
| --- | --- | --- |
| Rdzeń GPU | **PowerVR SGX531** (rev 110 w `config_kernel.h`), ISA **USSE** (2 potoki) | Ta sama generacja ISA co SGX530/545 w `The1TrueJoe/powervr_sgx` |
| Okno MMIO | `0xC2060000`, rozmiar `0x10000` (`MFG_AXI_BASE`) | Węzeł DT `gpu@c2060000` |
| IRQ | Vendor `120` (`MT6575_MFG_THALIA_IRQ_ID`, `IRQF_TRIGGER_LOW` w `osfunc.c`) | W GIC za `&sysirq`: SPI `120 - 32 = 88`, polaryzacja `IRQ_TYPE_LEVEL_LOW` (`<0 88 8>`) |
| Zegary MM2 | `g3d` (174), `mfg` (164), `mfg-half` (179), `gdc-share` (162), `gdc-half` (176) | Już zaimplementowane w `clk-mt6575-pd10.c` (`pd10_mm2_on`; `pd10_unprepare` zachowuje współdzielone bramki MM2) |
| Dodatkowe rejestry SoC | `MMSYS2_CONFG_BASE + 0x400` (bit 2), `+0x504` (`MFG_CORE_CK_SEL`), `+0x518` (idle); `MFG_APB_BASE` (GDC), `SYSRAM_MFG_SWITCH_BANK`, `SMI_LARB3_BASE + 0x70/0x74` | Sama brama zegara bez `MMSYS2+0x400` i wybranego zegara w `+0x504` nie wystarcza; odczyt `0xC2060000` przy wyłączonym zegarze może zawiesić magistralę |
| Przestrzeń BIF/MMU | **28-bit** (`SGX_FEATURE_ADDRESS_SPACE_SIZE = 28`), pojedynczy kontekst pamięci (1 `dir_list`, brak `MULTIPLE_MEM_CONTEXTS`) | Identyczne ograniczenie BIF jak w SGX530; wymaga mapy stert mieszczącej się w 256 MiB |
| Rejestry SGX531 (`sgx531defs.h`) | `CLKGATECTL` `0x0000`, `CLKGATECTL2` `0x0004`, `CLKGATESTATUS` `0x0008`, `CORE_ID` `0x0020`, `CORE_REVISION` `0x0024`, `SOFT_RESET` `0x0080`, `EVENT_KICK2` `0x0AC0`, `BIF_CTRL` `0x0C00`, `BIF_INT_STAT` `0x0C04` | W przeciwieństwie do SGX530 ma `CLKGATECTL2` i `EVENT_KICK2` (wspólne z SGX545) |

---

## Etapy wczesnego uruchomienia na Linux 5.19

Wszystkie etapy testowe uruchamiamy **wyłącznie z RAM (Recovery IMG)** i za flagą opt-in (`PD10_SGX_PROBE=1`), nigdy jako domyślny zapis do eMMC, ponieważ zawieszony blok SGX potrafi zablokować magistralę do twardego resetu.

### Etap 1 — Bezpieczna identyfikacja i telemetria sprzętowa (`pd10-sgx-probe`, wdrożone jako opt-in)
* **Cel:** Uzyskać rzeczywiste dane z krzemu PD10 na kernelu 5.19 bez inicjowania kolejki 3D ani DMA.
* **Zakres:**
  * Włączenie domeny `MM1 → MM2` i 5 zegarów SGX przez `clk-mt6575-pd10`.
  * Odczyt `MMSYS2_CONFG` (`0x400`, `0x504`, `0x518`) oraz opcjonalne ustawienie bitu 2 w `0x400` (`yecon,sgx-mmsys2-enable`), a potem sprawdzenie bramki bezpieczeństwa `pd10_sgx_mmio_gate()` (`+0x400` bit 2 i `+0x504[2:0] != 0`) przed dotknięciem `0xC2060000`.
  * Odczyt wyłącznie bezpiecznych rejestrów sprzed resetu (`CLKGATECTL`, `CLKGATECTL2`, `CLKGATESTATUS`, `CORE_ID`, `CORE_REVISION`, `SOFT_RESET`, `BIF_CTRL`, `BIF_INT_STAT`) oraz sprawdzenie mapowania IRQ SPI 88 (`IRQ_TYPE_LEVEL_LOW`).
  * Publikacja wyniku w `dmesg`, `/sys/bus/platform/devices/c2060000.gpu/sgx_info` oraz eksport `PD10-Logs/sgx-probe.txt` na kartę SD (bez fakingu `GPU_3D`).
* **Kryterium zaliczenia:** Powtarzalny odczyt niezerowego `CORE_ID` i `CORE_REVISION` w kolejnych bootach Recovery.

### Etap 2 — Prąd, GDC/SYSRAM i przerwania (`MFG_APB` + `SYSIRQ`)
* **Cel:** Przejście z samego odczytu ID do gotowości bloku `MFG` i potwierdzonego IRQ.
* **Zakres:**
  * Przeniesienie z `sysutils_linux.c` inicjalizacji `SMI_LARB3` (`0x70`/`0x74`), `SYSRAM_MFG_SWITCH_BANK`, `MFG_APB` GDC oraz ograniczonego czasowo `SysDeInitGDC` (zamiast pętli `while(1)`).
  * Potwierdzenie polaryzacji i obsługi przerwania `SPI 88` po `SOFT_RESET` / kontrolowanym zdarzeniu testowym.

### Etap 3 — Wybór ścieżki właściwego sterownika 3D
Po zaliczeniu Etapów 1–2 i zebraniu binariów stock (`collect-stock-evidence.py`) są dwie drogi:
* **Ścieżka A (otwarty stos — `The1TrueJoe/powervr_sgx`):**
  1. Dodać `sgx531_regs`, `sgx531_heaps` (28-bit) i wpis `cores[]` do `drm/powervr_sgx/pvrsgx_core.c` oraz obsługę `clk_bulk` w `pvrsgx_of.c`.
  2. Zbudować/dostosować mikrokod `sgx531_ukernel.bin` (oparty o `sgx530`/`sgx545`, bo SGX531 ma `EVENT_KICK2`).
  3. Zdecydować o backporcie `drm/powervr_sgx` (z Linux 7.3.3 do 5.19) albo aktualizacji bazy kernela + wdrożeniu DRM/KMS dla `pd10-mt6575-display` i Mesy `sgx` na partycji `SYSTEM`.
* **Ścieżka B (klasyczny port DDK 1.8@905891):**
  1. Port `pvrsrvkm` + `mtklfb` z `Demeterp/w732_kernel_src` na Linux 5.19 (`osfunc.c`, `mmap.c`, `sysutils_linux.c`).
  2. Dopasowanie userspace z `collect-stock-evidence.py` (Bionic + `libhybris` albo natywne biblioteki DDK 1.8).
