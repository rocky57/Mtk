---
name: port-diagnose
description: Diagnozuje bledy lub objawy dzialania (np. zly dzwiek mimo braku bledow w kernelu) dla wskazanego modulu w .port/modules/<modul>/ i uklada plan 1 malego kroku testowego albo niezaleznej macierzy diagnostycznej w jednym boocie. Nie pisze calych plikow kodu.
---

# Czesc 1: Diagnoza i plan kroku

## Zasady
1. Najpierw uruchom:
   `python3 .agents/skills/shared/scripts/triage.py --module <modul> --symptom "<opis objawu>"`
   Domyślnie jako najnowszy log sprzętowy wybieraj najnowszy wg `mtime` spomiędzy udziału sieciowego SMB (gdyby nie istniał, odpal `open smb://pliki/Dane` i poczekaj na otworzenie) **`/Volumes/Dane/PD10/Logs/boot-*`** (`\\pliki\Dane\PD10\Logs`, z `sgx-probe.txt` i `kernel-boot.log`) oraz **`~/Downloads/PD10-USB-*.log`** (fallback: `.port/modules/<modul>/boot.log`). Duże logi analizuj zawsze oszczędnie tokenowo przez `.agents/skills/log-investigate/scripts/log_probe.py` (nigdy nie czytaj całego pliku przez `read_file`).
2. **Nie pisz pelnych plikow kodu ani dlugich rozprawek.** Powiaz objaw lub logi z `git diff`, zegarami, zasilaniem/pinctrl, DTS, formatami/buforami i sterownikiem modulu.
3. **Audyt długu technicznego i integracji (obowiązkowy):** przed ułożeniem planu sprawdź krótko (`grep` po powiązanych sterownikach, `init`, `rebuild.sh`, userspace), czy:
   - nie zostały protezy/obejścia z wcześniejszych testów rollforward (np. polling zamiast sprzętowego IRQ, sztuczne kagańce zegara/DMA/bus-width, długie `udelay` pisane pod `HZ=100`, sztywne `schedule_timeout(N)` bez `msecs_to_jiffies()`, podwójne VSYNC, selftesty odpalane bez przełącznika),
   - nowo wdrażana funkcja (np. `drm_kms`, `hrtimers`, sprzętowe IRQ, DMA, vcodec) nie wymaga przełączenia innych miejsc w kodzie, żeby realnie z niej korzystały zamiast starej ścieżki fallback (np. `simplefb`/`CPU_RGB565` → KMS, `NSEC_PER_SEC/HZ` → stały okres hrtimer). Jeśli znajdziesz taki dług w zasięgu kroku — uwzględnij jego posprzątanie w `PLAN_KROKU.md`.
4. Dobierz strategię do objawu:
   - Gdy przyczyna jest już blisko (konkretny błąd / jasny ślad) — ułóż plan **jednego małego kroku** naprawczego.
   - Gdy blok sprzętowy milczy (np. brak błędu, `ERR=0`, a efekt zerowy — jak w `sgx_ta`, `gps`, `3g`, `audio`) — zamiast zawężać po 1 sondzie na build, ułóż plan **jednobootowej macierzy niezależnych testów diagnostycznych**: każdy wariant startuje z tego samego czystego stanu bazowego (reset/restore przed każdym testem), testy **nie wykluczają się wzajemnie** i logują zwartą tabelę wyników (`NAME=...` + kluczowe rejestry/sygnatury/liczniki).
5. Zapisz zwięzły plan do `.port/modules/<modul>/PLAN_KROKU.md` (maks. 18 linii: hipoteza, zakres/plik/funkcja, zmiana lub lista testów macierzy, weryfikacja).

## Format odpowiedzi
* **Hipoteza (1-2 zdania)** - najbardziej prawdopodobna przyczyna.
* **Plan kroku** - zapisany w `.port/modules/<modul>/PLAN_KROKU.md` i krótko podsumowany (max 5 punktów).
