---
name: port-diagnose
description: Diagnozuje błędy lub objawy działania (np. zły dźwięk mimo braku błędów w kernelu) dla wskazanego modułu w .port/modules/<moduł>/ i układa plan 1 małego kroku testowego. Nie pisze całych plików kodu.
---

# Część 1: Diagnoza i plan 1 kroku

## Zasady
1. Najpierw uruchom:
   `python3 .agents/skills/shared/scripts/triage.py --module <moduł> --symptom "<opis objawu>"`
2. **Nie pisz pełnych plików kodu ani długich rozprawek.** Powiąż objaw lub logi z `git diff`, zegarami, zasilaniem/pinctrl, DTS, formatami/buforami i sterownikiem modułu.
3. Zapisz zwięzły plan **tylko jednego małego kroku testowego** do `.port/modules/<moduł>/PLAN_KROKU.md` (maks. 12 linii: hipoteza, zakres/plik/funkcja, zmiana, weryfikacja).

## Format odpowiedzi
* **Hipoteza (1–2 zdania)** — najbardziej prawdopodobna przyczyna.
* **Plan 1 kroku** — zapisany w `.port/modules/<moduł>/PLAN_KROKU.md` i krótko podsumowany (max 5 punktów).
