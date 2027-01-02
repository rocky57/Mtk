---
name: pd10-mesa-perf
description: Diagnozuj opóźnienia Nano Home na PD10 SGX531, analizuj pomiary M12, wdrażaj jeden sprawdzalny krok Mesa lub DRM i przygotuj bezpieczne OTA. Użyj przy spadkach FPS, timeoutach, pomiarach Buddy i belki oraz zmianach TA, FBO i synchronizacji.
---

# Wydajność SGX531 na PD10

Pracuj po polsku. Łącz procedury z sąsiednich skilli [port-diagnose](../port-diagnose/SKILL.md), [port-patch](../port-patch/SKILL.md) i wiedzę [sgx-open-stack](../sgx-open-stack/SKILL.md). Sprawdź AGENTS.md i wymagane instrukcje projektu.

## Ustal wynik bazowy

1. Sprawdź HEAD, diff i historię zmienianych ścieżek, rewizję działającego buildu oraz manifest pd10-ota-latest. Oddziel kompilację, publikację i instalację. Nie mieszaj logów z różnych uruchomień.
2. Uruchom w Codex z katalogu repo `python3 .agents/skills/shared/scripts/triage.py --module mesa --symptom "opis objawu"`. Dla kernela wybierz gpu lub sgx_ta. Przeczytaj STATUS.md i PLAN_KROKU.md modułu oraz [.port/modules/mesa/PERF.md](../../../.port/modules/mesa/PERF.md).
3. Analizuj przekazane logi przez log_probe.py i parser `python3 tools/pd10-mesa-perf.py /ścieżka/sgx-performance.txt`. Bez pełnej macierzy opisz brakujące dane. Sprawdź sgx-nano-home.txt, sgx-kms.txt, kernel-boot.log oraz sgx-ta.txt przy TA. Potwierdź GPU_UI, format bufora, ścieżkę KMS, zgodność pikseli i aktualność obrazu.
4. Najpierw zbadaj timeouty i BIF. Przy poprawnym wykonaniu porównaj CLEAR, RECT, TEXTURE i STATIC_HOME z BUDDY i SHADE. Sprawdź takty MFG, oczekiwanie na IRQ, zbędne kopie, polling, wybudzenia, limity animacji i fallback. Ustal największą mierzalną składową i odróżnij ją od hipotezy o przyczynie.

## Zrealizuj jeden krok

- Zapisz hipotezę, zakres, zmianę i weryfikację w PLAN_KROKU.md modułu, maksymalnie 18 linii. Dla niezależnych hipotez przygotuj macierz w jednym boocie. Przywracaj punkt wyjścia przed każdym wariantem. Błąd piksela nie blokuje niezależnych prób. Po utracie kontekstu kontynuuj dopiero po potwierdzonym odzyskaniu stanu.
- Zastosuj minimalny diff. Zachowaj działającą ścieżkę i zgodność ABI. Zaktualizuj STATUS.md w maksymalnie 15 liniach oraz historię w PERF.md. Zapisuj SHA, build, boot, wyniki, decyzję i następny krok. Nie promuj niezweryfikowanej zmiany.
- W Codex sprawdź diff, testy M12, testy zmienionych modułów i `python3 tools/pd10-quality.py --timeout 1200`. Sprawdź build ARM oraz logi CI dla dokładnego SHA. Przy awarii znajdź pierwszą nieudaną komendę. Wyniki hosta i PD10 raportuj oddzielnie.
- W Termuksie wyłącznie Git i Bash. Bez testów, kompilacji, lintowania i narzędzi jakości również pośrednio. Dostarcz jeden skrypt z osadzonym patchem, sprawdzeniem SHA, osobnym checkoutem, git apply --index i pushem bez force. Sprawdź skrypt i odtworzenie patcha w Codex. Nie scalaj automatycznie do main.
- Dla Mesy i Nano Home użyj pd10/mesa-hot-ota/* po sprawdzeniu workflow i zgodności manifestu. Przy zmianach .ko użyj pełnego buildu i sprawdź warunek publikacji. Nie uruchamiaj konkurujących publikacji do pd10-ota-latest. Po instalacji powtórz macierz i porównaj wyniki z bazą.
