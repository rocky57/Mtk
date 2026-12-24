---
name: port-patch
description: Realizuje plan z .port/modules/<modul>/PLAN_KROKU.md (minimalny fix albo niezalezna macierz diagnostyczna w 1 boocie) jako minimalny unified diff (diff -u) i aktualizuje .port/modules/<modul>/STATUS.md. Nie wykracza poza plan.
---

# Czesc 2: Minimalny patch i aktualizacja stanu

## Zasady
1. Przeczytaj `.port/modules/<modul>/PLAN_KROKU.md` oraz tylko te fragmenty plikow, ktorych dotyczy ten krok. **Nie czytaj calych duzych plikow ani calego repozytorium.**
2. Zwróć **wyłącznie minimalny `unified diff` (`diff -u`)** realizujący plan z `PLAN_KROKU.md` (nie przepisuj całych plików).
3. Jeśli plan zawiera macierz diagnostyczną (dla dowolnego modułu: `sgx_ta`, `gps`, `3g`, `audio` itd.), zadbaj żeby testy były **niezależne i niewykluczające się**: przed każdym wariantem przywróć czysty stan bazowy (żeby poprzedni test nie zatruwał kolejnego), nie przerywaj całej macierzy po pierwszym błędzie (`ERR!=0`), i wypisuj jedną parsowalną linię wyniku na test.
4. Zaktualizuj `.port/modules/<modul>/STATUS.md` (maks. 15 linii): co zmieniono, czego oczekujemy na urzadzeniu i jaki jest nastepny krok.

## Format odpowiedzi
* Krotki `diff -u` (tylko niezbedne linie).
* Potwierdzenie aktualizacji `.port/modules/<modul>/STATUS.md` (1 zdanie).
