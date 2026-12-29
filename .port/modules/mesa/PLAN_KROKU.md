# Plan kroku: mesa (cache warstwy dla Hero Zegar/Kalendarz + pełny kalendarz z listą wydarzeń)

- **Log sprzętowy (`boot-2ffd74ba`, `b367-3957de6`)**:
  - Poprzedni krok w 100% skuteczny: `CPU_BUSY_PCT=17.3–19.3%`, `D_TASKS count=0 streak=0`, `load=0.40–0.65`, `GPU_US=7860` (`7.8 ms/klatkę`), `MINI_MESA=PASS frames=174 fps=17.38`.
  - **Dlaczego przesuwanie Hero (Zegar↔Kalendarz) nadal laguje?** `bento_home_cache` działał tylko przy `sh_now > 0` (pasek górny), a `hero_slide_x`/`hero_drag_dx` unieważniały cache — każda klatka przesuwania Hero przerysowywała całe `1024x600` (tło + 5 pozostałych kafelków + dok + pełny blit `1.2 MB`).
  - **Dlaczego pełny kalendarz pokazywał tylko 1 wydarzenie i nie otwierał się po kliknięciu dnia?** `bento_touch_home` zmieniał tylko `cal_view_day` bez `calendar_screen=1`, a `nano-net.c` (`agenda_refresh`) zapisywał do `/run/pd10/net-calendar.txt` wyłącznie jedno najbliższe wydarzenie.
- **Zakres**:
  - `current/payload/home/bento-ui.h` (wspólny cache pulpitu dla Hero + paska, kliknięcie mini-kalendarza -> pełny ekran)
  - `current/payload/nanonet/nano-net.c` (`agenda_refresh`: zapis pełnej listy wydarzeń do `/run/pd10/net-calendar-all.txt`, bez zmiany formatu `net-calendar.txt`)
  - `current/payload/home/calendar-ui.h` (odczyt `net-calendar-all.txt`: kropki na wszystkich dniach miesiąca + lista wszystkich wydarzeń na pełnym ekranie)
- **Zmiana (1 krok)**:
  1. W `bento-ui.h`: wykluczyć `hero_slide_x`/`hero_drag_dx` z klucza statycznego tła, dodać lekki cache kafelka Hero / pulpitu tak, by ruch `hero_slide_x`/`hero_drag_dx` kopiował z cache i przerysowywał wyłącznie wnętrze karty Hero (`404×350`) zamiast całego ekranu.
  2. W `bento-ui.h`: kliknięcie dnia lub obszaru mini-kalendarza (`hero_page == 1`, poza `<`/`>` i dolnym paskiem) ustawia wybrany dzień i od razu otwiera pełnoekranowy kalendarz (`calendar_screen = 1`).
  3. W `nano-net.c` + `calendar-ui.h`: zapisać posortowaną listę do 64 wydarzeń do `/run/pd10/net-calendar-all.txt` i wyświetlić w pełnoekranowym kalendarzu wszystkie wydarzenia (z wyróżnieniem wybranego dnia oraz kropkami w siatce miesiąca).
- **Weryfikacja**: Host (`test-bento-reorg.py`, `test-bento-clock.py`, `test-net.py` / parser kalendarza, `git diff --check`); PD10: płynne przesuwanie Zegar↔Kalendarz bez lagu, kliknięcie mini-kalendarza otwiera pełny ekran z listą wszystkich wydarzeń.
