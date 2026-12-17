---
name: port-patch
description: Realizuje plan z .port/modules/<moduł>/PLAN_KROKU.md jako minimalny unified diff (diff -u) i aktualizuje .port/modules/<moduł>/STATUS.md. Nie wykracza poza plan 1 kroku.
---

# Część 2: Minimalny patch i aktualizacja stanu

## Zasady
1. Przeczytaj `.port/modules/<moduł>/PLAN_KROKU.md` oraz tylko te fragmenty plików, których dotyczy ten 1 krok. **Nie czytaj całych dużych plików ani całego repozytorium.**
2. Zwróć **wyłącznie minimalny `unified diff` (`diff -u`)** realizujący 1 krok z `PLAN_KROKU.md`. Nie przepisuj całych plików.
3. Zaktualizuj `.port/modules/<moduł>/STATUS.md` (maks. 15 linii): co zmieniono, czego oczekujemy na urządzeniu i jaki jest następny krok.

## Format odpowiedzi
* Krótki `diff -u` (tylko niezbędne linie).
* Potwierdzenie aktualizacji `.port/modules/<moduł>/STATUS.md` (1 zdanie).
