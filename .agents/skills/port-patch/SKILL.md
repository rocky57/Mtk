---
name: port-patch
description: Realizuje plan z .port/modules/<modul>/PLAN_KROKU.md jako minimalny unified diff (diff -u) i aktualizuje .port/modules/<modul>/STATUS.md. Nie wykracza poza plan 1 kroku.
---

# Czesc 2: Minimalny patch i aktualizacja stanu

## Zasady
1. Przeczytaj `.port/modules/<modul>/PLAN_KROKU.md` oraz tylko te fragmenty plikow, ktorych dotyczy ten 1 krok. **Nie czytaj calych duzych plikow ani calego repozytorium.**
2. Zwroc **wylacznie minimalny `unified diff` (`diff -u`)** realizujacy 1 krok z `PLAN_KROKU.md`. Nie przepisuj calych plikow.
3. Zaktualizuj `.port/modules/<modul>/STATUS.md` (maks. 15 linii): co zmieniono, czego oczekujemy na urzadzeniu i jaki jest nastepny krok.

## Format odpowiedzi
* Krotki `diff -u` (tylko niezbedne linie).
* Potwierdzenie aktualizacji `.port/modules/<modul>/STATUS.md` (1 zdanie).
