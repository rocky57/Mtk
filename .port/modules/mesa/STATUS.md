# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-2ffd74ba`, `b367-3957de6`)**:
  - `CPU_BUSY_PCT=17.3–19.3%`, `D_TASKS count=0 streak=0`, `load=0.40–0.65`, `GPU_US=7860` (`7.8 ms/klatkę`), `MINI_MESA=PASS frames=174 fps=17.38`.
  - Pozostały lag dotyczył przesuwania Hero (`Zegar ↔ Kalendarz`, nieobjętego cache'em), a pełnoekranowy kalendarz nie otwierał się po kliknięciu dnia i dostawał z `nano-net` tylko 1 wydarzenie.
- **Zmieniono**:
  - `current/payload/home/bento-ui.h` + `current/payload/home/nano-home.c`: zunifikowany, automatyczny cache 2 warstw (`bento_home_cache` + `bento_hero_bg`, osobne hashe `base_key`/`hero_key`) + dirty-rect blit (`ui_dirty_*`) na `/dev/fb0` (przesuwanie Hero przerysowuje i kopiuje tylko `404×350`, a ruch paska tylko wiersze `0..max_sh+16`; powrót z pod-ekranów odtwarza pulpit w ~2 ms).
  - `current/payload/home/bento-ui.h`: kliknięcie dnia lub mini-kalendarza otwiera pełnoekranowy kalendarz dokładnie na klikniętym dniu i miesiącu (`calendar_open_view`).
  - `current/payload/nanonet/nano-net.c` + `current/payload/home/calendar-ui.h`: zapis pełnej posortowanej listy do 64 wydarzeń w `/run/pd10/net-calendar-all.txt` (bez zmiany formatu `net-calendar.txt`), kropki w siatce na wszystkich dniach z wydarzeniami i lista wszystkich wydarzeń na pełnym ekranie.
- **Oczekiwane na urządzeniu**: płynne przesuwanie `Zegar ↔ Kalendarz` i paska górnego bez przycięć, natychmiastowy pełny kalendarz z listą wszystkich wydarzeń po kliknięciu.
- **Następny krok**: commit + push → build CI → aktualizacja OTA (wystarczy Delta-OTA, zmieniono tylko `nano-home` i `nano-net`!) → weryfikacja na PD10.
