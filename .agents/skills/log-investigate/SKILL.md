---
name: log-investigate
description: Oszczędna tokenowo analiza logów (kernel, dmesg, boot.log, pstore, SMB/Wi-Fi/audio/GPU, logi CI/GitHub Actions) przy użyciu lokalnego skryptu filtrującego i deduplikującego przed wczytaniem do kontekstu. Używaj zawsze, gdy użytkownik prosi o analizę, sprawdzenie lub porównanie dużych plików albo katalogów logów.
---

# Oszczędna inwestygacja logów (`log-investigate`)

## Twardy budżet tokenów (Zasady)
1. **NIGDY nie czytaj całego dużego pliku logu przez `read_file`.** Całe skanowanie, liczenie i deduplikację wykonuje lokalny skrypt `.agents/skills/log-investigate/scripts/log_probe.py` (0 tokenów za przetwarzanie).
2. **Zawsze zacznij od 1 wywołania `log_probe.py` w trybie podsumowania** (limit domyślny 70 linii — ok. 300–500 tokenów zamiast dziesiątek tysięcy):
   ```bash
   python3 .agents/skills/log-investigate/scripts/log_probe.py <plik_lub_katalog>
   ```
3. **Dopytuj wyłącznie wąskim cięciem (maks. 1–2 dodatkowe wywołania):**
   - Wzorzec z kontekstem: `python3 .agents/skills/log-investigate/scripts/log_probe.py <ścieżka> -q "<regex>" -C 3 --max-blocks 6`
   - Konkretna linia z podsumowania: `python3 .agents/skills/log-investigate/scripts/log_probe.py <plik> --around <nr_linii> -C 8`
   - Porównanie dwóch bootów (tylko nowe i rozwiązane błędy): `python3 .agents/skills/log-investigate/scripts/log_probe.py <stary.log> --diff <nowy.log>`
4. **Ochrona sekretów:** skrypt automatycznie pomija pliki `secret`/`token` oraz symlinki i maskuje hasła/tokeny w wyjściu. Nie obchodź tego ręcznym `cat`.
5. **Powiąż z kodem oszczędnie:** sięgaj po `read_file` tylko dla konkretnej funkcji/zakresu linii wskazanego przez błąd z logu.

## Format odpowiedzi
* **Werdykt (1–2 zdania)** — co poszło nie tak albo co zostało potwierdzone.
* **Kluczowe dowody** — maks. 5 wypunktowań z dokładnymi numerami linii (`L<nr>`), nazwą pliku i krótkim cytatem.
* **Następny krok** — 1 konkretne działanie (lub komenda testowa / plik do poprawy).
