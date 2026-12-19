---
name: gh-build-investigate
description: Oszczędna tokenowo analiza nieudanych buildów, testów i błędów w GitHub Actions (status runów, nieudane kroki, adnotacje, filtrowanie logów .zip oraz mapowanie błędu na konkretny krok workflowu i commit). Używaj zawsze, gdy użytkownik zgłasza nieudany build na GitHubie / CI / Actions albo prosi o sprawdzenie statusu workflowów.
---

# Oszczędna analiza buildów GitHub Actions (`gh-build-investigate`)

## Zasady (twardy budżet tokenów)
1. **NIE zrzucaj surowego JSON-a z `api.github.com` ani całych logów CI do kontekstu.** Zawsze używaj lokalnego skryptu `.agents/skills/gh-build-investigate/scripts/gh_probe.py` (zwraca maks. ~70 linii).
2. **Krok 1 — sprawdź najnowsze nieudane buildy (1 wywołanie):**
   ```bash
   python3 .agents/skills/gh-build-investigate/scripts/gh_probe.py --latest-failed
   ```
   (Lub dla listy ostatnich runów: `gh_probe.py --limit 8`, a dla konkretnego runa: `gh_probe.py --run <ID>`).
3. **Krok 2 — wyciągnij sam błąd z logu (bez czytania całości):**
   - Jeśli w środowisku jest `GITHUB_TOKEN`/`GH_TOKEN`: `python3 .agents/skills/gh-build-investigate/scripts/gh_probe.py --logs <RUN_ID>`
   - Jeśli użytkownik wskazał pobrany plik `.zip` z logami Actions: `python3 .agents/skills/gh-build-investigate/scripts/gh_probe.py --zip <plik.zip>`
   - Jeśli brak tokenu (publiczne repo bez surowych logów): odczytaj **wyłącznie** definicję nieudanego kroku w `.github/workflows/*.yml`, sprawdź `git show --stat <sha>` oraz (gdy możliwe) zreprodukuj pojedynczy nieudany test/kompilację lokalnie z flagami CI (np. GCC `-std=c99`/`-std=gnu11 -O2 -Wall -Wextra -Werror`).
4. **Krok 3 — korelacja z kodem:** czytaj przez `read_file` tylko konkretne funkcje/linie powiązane z błędem, nie całe pliki.

## Format odpowiedzi
* **Status builda** — nazwa workflowu, `run_id`, commit, nieudany krok i czas trwania.
* **Przyczyna źródłowa** — konkretny komunikat błędu / adnotacja + plik i linia w repo.
* **Fix i weryfikacja** — minimalna poprawka (lub plan 1 kroku) i komenda testowa.
