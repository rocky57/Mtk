# PD10 SGX531 — plan adaptacji `The1TrueJoe/powervr_sgx`

Źródło zewnętrzne (zapisane raz, bez konieczności ponownego przeglądania repozytorium przy każdym kroku):
- Repo: `https://github.com/The1TrueJoe/powervr_sgx`
- Wcześniej użyty punkt odniesienia w tym repo: commit `ec4f94e` (`docs/ISA.md`, `tools/tex/sgxtex.c`, `sgx_frame.c` — patrz [SGX531-FRAME.md](file:///Users/admin/git/Mtk/docs/SGX531-FRAME.md)).
- Uwaga: projekt **OpenSGX** (`sslab-gatech/opensgx`) dotyczy **Intel SGX** (enklawy CPU) i nie ma związku z PowerVR SGX531. `openpvrsgx` to głównie stary `pvrsrvkm` dla zamkniętych blobów.

## 1. Struktura `The1TrueJoe/powervr_sgx`

| Katalog | Rola | Licencja |
|---|---|---|
| `drm/powervr_sgx` | Sterownik jądra DRM (`GEM shmem`, `drm_gpuvm`, `drm_sched`, sync objects, runtime PM, recovery) | GPL-2.0-only (uAPI: GPL-2.0-only WITH Linux-syscall-note lub MIT) |
| `ukernel/` | Otwarty mikrokod GPU w asemblerze USSE (zastępuje binarny mikrokod Imagination) | MIT |
| `mesa/` | Sterownik Mesa Gallium (`sgx`, patch series np. Mesa 26.2.5) z natywnym kompilatorem **NIR → USSE** (OpenGL 2.1, GLES 2.0, EGL, GBM, GLX, DRI3) | MIT |
| `tools/` | `tools/isa/asm.py` (assembler/disassembler USSE), `tools/tex/sgxtex.c`, dekodery command streamów, testy instrukcji, narzędzia PDS, emulator mikrokernela offline | MIT |
| `docs/porting/` | Poradnik portowania oraz „fact sheets” per rdzeń USSE | MIT / dokumentacja |
| `kernel/`, `libpvr/` | Ścieżka legacy (port GPL `pvrsrvkm` Intel/Imagination) — **nie używamy** w docelowym otwartym stacku | GPL-2.0 |

## 2. Status rdzeni w upstreamie vs nasz PD10

- **SGX545** (Intel Cedarview / CE5300): główny, działający rdzeń w `powervr_sgx`.
- **SGX530** (TI OMAP3 / AM335x): rodzina **USSE** (ten sam wariant ISA co SGX545/531), w `powervr_sgx` oznaczony jako w trakcie bring-upu / wstrzymany (init + ID działają, pierwsza klatka mikrokernela WIP).
- **SGX531** (PD10 / MT6575, ID `0x01160000`, rev `0x00010100`, Linux 5.19 ARM): ta sama rodzina **USSE** (instrukcje 64-bit). W naszym repo **mamy już przewagę na starcie**: działające zasilanie/zegary/reset, BIF MMU i Stage 6–8 ISP/TSP (`BAD_PIXELS=0`, ~35–44 ms dla `1024x600`).

## 3. Co przenosimy, a co zostawiamy swoje

### Przenosimy / wzorujemy się (MIT → bezpieczne do adaptacji)
1. **Kodowanie instrukcji USSE** (`docs/ISA.md`, `tools/isa/asm.py`) — baza do shaderów pikselowych i wierzchołkowych bez pisania assemblera od zera.
2. **Backend kompilatora `NIR → USSE`** (`mesa/`) — rozwiązuje najtrudniejszy problem (GLSL ES → kod maszynowy USSE).
3. **Narzędzia** (`tools/tex/sgxtex.c`, dekodery PDS / command streamów) — weryfikacja układów tekstur, mipmap i słów sterujących.
4. **Wzorce DRM uAPI** (`drm/powervr_sgx`, MIT/Linux-syscall-note) — gdy przejdziemy z jednorazowego `pd10-sgx-probe.c` na prawdziwy DRM.

### Zostawiamy własne (PD10 / MT6575)
1. Bring-up platformy: zegary, reset, zasilanie, DT, MMU/BIF w [pd10-sgx-probe.c](file:///Users/admin/git/Mtk/current/payload/module/pd10-sgx-probe.c) (nie potrzebujemy `gma500`).
2. Zweryfikowane na sprzęcie rejestry z `/Users/admin/Downloads/sgx531defs.h` i `libsrv_init.asm`.
3. Testy regresji Stage 6–8 i raportowanie SMB (`sgx-summary.txt`, `sgx-stage6..9.txt`, `sgx-ta.txt`).

## 4. Plan etapowy (od `sgx_ta` do OpenGL ES 2.0)

### Faza 0 — Domknięcie `sgx_ta` (aktywna)
- Cel: sprzętowy `TA_SUBMIT=PASS` (`TA_IRQ=1`), brak błędu `BIF=0000c002/0001f000`, połączenie `TE_PSGREGION_BASE` z `ISP_RGN_BASE` z Stage 6–8 (`BAD_PIXELS=0`).
- Narzędzia: `/port-diagnose sgx_ta` i `/port-patch sgx_ta` + [STATUS.md](file:///Users/admin/git/Mtk/.port/modules/sgx_ta/STATUS.md).

### Faza 1 — Fact sheet SGX531 + toolchain USSE (host)
- Spisać różnice `SGX531 (0x01160000 rev 0x00010100)` względem `SGX530`/`SGX545` (rozmiar pamięci, liczba USSE/pipes, offsety rejestrów z `sgx531defs.h`, pola `MTE`/`TE`/`DPM`/`VDM`).
- Uruchomić/zaadaptować `tools/isa/asm.py` na hoście i potwierdzić, że odtwarza nasze działające bajty pixel shaderów ze Stage 6–8 (test bit-for-bit lub semantyczny).
- Zbudować minimalny testowy vertex shader + pixel shader przez assembler.

### Faza 2 — Warstwa DRM/GEM + kolejkowanie zadań (kernel 5.19)
- Oddzielić ścieżkę produkcyjną od testowego `pd10-sgx-probe.c` (albo rozbudować o minimalne DRM: GEM BO, per-context BIF page tables, `drm_sched` lub kolejka IRQ + fence, reset/recovery przy BIF fault).
- Dopasować uAPI do wymagań backendu z `mesa/` (opcjonalnie podjąć decyzję: mikrokod otwarty `ukernel/` vs host-submitted TA+3D).

### Faza 3 — Adaptacja kompilatora `NIR → USSE`
- Wyodrębnić / skonfigurować backend `mesa/` dla profilu `SGX531` (wyłączyć cechy specyficzne dla `SGX545`).
- Przejść testy kompilacji na hoście dla prostych shaderów GLSL ES 2.0 (flat color, vertex color, texture2D, blending, MVP matrix).
- Uruchomić skompilowane shadery przez nasze ioctl na PD10 (bez pełnego GLES najpierw).

### Faza 4 — Mesa Gallium `sgx` (OpenGL ES 2.0 + EGL)
- Spiąć backend `mesa/` z naszym kernel uAPI.
- Minimum do gier / UI 3D: VBO/IBO, tekstury RGBA/RGB565/ETC1, mipmapy, depth/stencil, blending, FBO.
- Osobny krok po stronie wyświetlania: KMS/DRM zero-copy scanout + vsync (zastąpienie `CPU_RGB565` na `fb0`).

## 5. Zasady pracy (oszczędność tokenów)
- Przed sięgnięciem po sieć sprawdź ten plik oraz [SGX531-FRAME.md](file:///Users/admin/git/Mtk/docs/SGX531-FRAME.md).
- Gdy potrzebny będzie konkretny plik z `The1TrueJoe/powervr_sgx`, pobierz go jednorazowo do lokalnego katalogu referencyjnego (np. `third_party/` lub `/Users/admin/Downloads/`) zamiast szukać go w sieci w kółko.
- Iteracje sprzętowe na PD10 prowadź wyłącznie przez `/port-diagnose` i `/port-patch`.
