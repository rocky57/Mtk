---
name: sgx-open-stack
description: Adaptuje otwarty stos PowerVR SGX (The1TrueJoe/powervr_sgx — USSE assembler, NIR->USSE compiler, Mesa Gallium, DRM uAPI) na PD10 / MT6575 (SGX531, Linux 5.19). Użyj przy pracach nad kompilatorem shaderów, Mesą, OpenGL ES 2.0, mikrokodem lub DRM dla SGX531 — zamiast ponownie przeglądać GitHuba.
---

# Adaptacja otwartego stosu SGX531 (PD10 / MT6575)

## 1. Lokalna baza wiedzy (zamiast szukania w sieci)
Zawsze najpierw przeczytaj tylko potrzebny fragment z:
- `docs/SGX531-OPEN-STACK-PLAN.md` — zapisana architektura `The1TrueJoe/powervr_sgx`, licencje (MIT vs GPL), różnice SGX545/530 vs SGX531 i fazy 0–4.
- `docs/SGX531-FRAME.md` — zweryfikowane offsety `libsrv_um.so`, układ klatki i powiązanie z `powervr_sgx` (`ec4f94e`).
- `.port/modules/sgx_ta/STATUS.md` — bieżący stan bring-upu sprzętowego TA.

Nie wyszukuj ponownie ogólników o `The1TrueJoe/powervr_sgx`, `OpenSGX` (to Intel SGX!) ani `openpvrsgx`. Jeśli brakuje konkretnego pliku źródłowego z upstreamu, poproś o jego jednorazowe pobranie lokalnie (np. do `Downloads/` lub wyznaczonego katalogu referencyjnego).

## 2. Granice zakresu
- **Nie zastępuj** tym skillem `/port-diagnose` i `/port-patch` — do diagnozy logów z PD10 i minimalnych patchów kernela w `pd10-sgx-probe.c` używaj tamtych skilli.
- Przed kodowaniem zmian w repozytorium sprawdź zasady jakości w `AGENTS.md` (w tym `python3 tools/pd10-quality.py` przed publikacją).
- **Licencje:** z `The1TrueJoe/powervr_sgx` bezpiecznie wzorujemy się na komponentach MIT (`mesa/`, `ukernel/`, `tools/`, `docs/`) oraz dual-licensed uAPI; sterownik jądra jest GPL-2.0-only.

## 3. Reguły techniczne dla PD10 / SGX531
- Rdzeń docelowy: **SGX531**, ID `0x01160000`, rev `0x00010100`, Linux 5.19 ARM (brak `gma500`).
- Rejestry sprzętowe weryfikuj względem `/Users/admin/Downloads/sgx531defs.h` oraz `libsrv_init.asm` — nie kopiuj offsetów `SGX545`/`SGX530` w ciemno.
- Najpierw **Faza 0 (`sgx_ta`)** i **Faza 1 (assembler USSE zgodny ze Stage 6–8)**, potem DRM/GEM i `NIR → USSE`.
- Testy na hoście (np. `python3 current/payload/module/test-sgx-policy.py`, `git diff --check`) nie zastępują weryfikacji na sprzęcie PD10 — zawsze jasno rozróżniaj wyniki host vs sprzęt.
