---
name: port-diagnose
description: Diagnozuje bledy lub objawy dzialania (np. zly dzwiek mimo braku bledow w kernelu) dla wskazanego modulu w .port/modules/<modul>/ i uklada plan 1 malego kroku testowego. Nie pisze calych plikow kodu.
---

# Czesc 1: Diagnoza i plan 1 kroku

## Zasady
1. Najpierw uruchom:
   `python3 .agents/skills/shared/scripts/triage.py --module <modul> --symptom "<opis objawu>"`
   Domyślnie jako najnowszy log sprzętowy sprawdzaj najnowszy plik `~/Downloads/PD10-USB-*.log` (wg czasu modyfikacji `mtime`, a gdy jest niedostępny — `.port/modules/<modul>/boot.log`). Duże logi `PD10-USB-*.log` analizuj zawsze oszczędnie tokenowo przez `.agents/skills/log-investigate/scripts/log_probe.py` (nigdy nie czytaj całego pliku przez `read_file`).
2. **Nie pisz pelnych plikow kodu ani dlugich rozprawek.** Powiaz objaw lub logi z `git diff`, zegarami, zasilaniem/pinctrl, DTS, formatami/buforami i sterownikiem modulu.
3. Zapisz zwiezly plan **tylko jednego malego kroku testowego** do `.port/modules/<modul>/PLAN_KROKU.md` (maks. 12 linii: hipoteza, zakres/plik/funkcja, zmiana, weryfikacja).

## Format odpowiedzi
* **Hipoteza (1-2 zdania)** - najbardziej prawdopodobna przyczyna.
* **Plan 1 kroku** - zapisany w `.port/modules/<modul>/PLAN_KROKU.md` i krotko podsumowany (max 5 punktow).
