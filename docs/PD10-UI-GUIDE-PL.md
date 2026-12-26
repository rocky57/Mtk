# Jak dodawać nowe ekrany i funkcje w UI (`nano-home`) na PD10

Ten dokument daje innemu agentowi pełny kontekst do implementacji nowego ekranu lub funkcji w `nano-home` (np. menu Bluetooth, ustawienia, panel diagnostyczny) bez konieczności przeszukiwania całego repozytorium.

## 1. Zasady obowiązkowe
- Przeczytaj `AGENTS.md`, `.github/copilot-instructions.md` oraz `docs/COPILOT-QUALITY-GATE-PL.md`.
- Przed publikacją/commitem uruchom `python3 tools/pd10-quality.py` (albo co najmniej odpowiednie testy `current/payload/home/test-*.py` i `current/payload/nanonet/test-net.py`).
- **Recovery (6 MiB) vs eMMC SYSTEM (512 MiB):** cięższe zależności (np. `bluez`, `dbus`, `mesa`) mogą trafiać wyłącznie do eMMC SYSTEM (`Dockerfile.*`), nigdy do 6 MiB Recovery.

## 2. Architektura UI (`1024x600`, framebuffer + dotyk)
- `current/payload/home/nano-home.c` — główna pętla zdarzeń (`poll()`), routing dotyku, renderowanie aktywnego ekranu.
- `current/payload/home/settings-ui.h` — ekran Ustawień, z którego otwiera się pod-ekrany (np. Wi-Fi, OTA, SMB, SGX).
- `current/payload/home/ota-ui.h` — **najczystszy wzorzec** osobnego ekranu:
  - własny stan (`static int <nazwa>_screen;`),
  - `<nazwa>_ui_open()`, `<nazwa>_ui_close()`,
  - `<nazwa>_ui_poll()` (nieblokujący odczyt plików statusu z `/run/pd10/`),
  - `<nazwa>_ui_render()` (rysowanie przez `rect()`, `text()`, `text_wrap_clip()`, `wifi_button()`),
  - `<nazwa>_ui_touch(int x, int y)` (obsługa kliknięć przez `hit(x, y, bx, by, bw, bh)`).
- **Ważne dla kompilatora (`-Wall -Wextra -Werror` na GCC 13 i Clang):**
  - Zawsze włączaj potrzebne nagłówki (np. `<time.h>` dla `clock_gettime`).
  - Unikaj nieużywanych zmiennych/funkcji (`__attribute__((unused))` jeśli potrzebne) oraz ostrzeżeń `-Werror=format-truncation` przy `snprintf` (używaj precyzji typu `%.63s`).

## 3. Komunikacja UI ↔ backend (`nano-home` ↔ `nano-net`)
UI nigdy nie blokuje głównego wątku na operacjach sieciowych ani długich komendach systemowych.
1. `nano-home` zapisuje żądanie do pliku-skrzynki w `/run/pd10/` (wzorzec: `ota_ui_send()` w `ota-ui.h`).
2. `current/payload/nanonet/nano-net.c` odbiera żądanie w swojej pętli, wykonuje akcję w tle (worker / `fork`) i zapisuje wynik do pliku statusu w `/run/pd10/` (np. `/run/pd10/<modul>-status.txt`).
3. `nano-home` w `<nazwa>_ui_poll()` odczytuje plik statusu i odświeża ekran.

## 4. Gdzie podpiąć nowy ekran (checklista)
1. Utwórz `current/payload/home/<nazwa>-ui.h` na wzór `ota-ui.h`.
2. W `current/payload/home/nano-home.c`:
   - dodaj `#include "<nazwa>-ui.h"`,
   - podepnij `<nazwa>_ui_poll()`, `<nazwa>_ui_render()` i `<nazwa>_ui_touch(x, y)` tam, gdzie są pozostałe ekrany (`ota_screen`, `smb_log_screen`).
3. W `current/payload/home/settings-ui.h` dodaj przycisk otwierający `<nazwa>_ui_open()`.
4. Jeśli funkcja wymaga backendu / skanowania / BlueZ:
   - dodaj obsługę akcji w `current/payload/nanonet/nano-net.c`,
   - jeśli potrzebne są pakiety/usługi w systemie (np. `bluez` na eMMC), dodaj je w `current/payload/Dockerfile` oraz start w `current/payload/init`.

## 5. Testy regresyjne
- Dodaj test `current/payload/home/test-<nazwa>-ui.py` na wzór `current/payload/home/test-ota-ui.py` (testujący otwieranie ekranu, `hit()` dla przycisków, obsługę skrzynki i timeoutów).
- Uważaj na istniejące testy (`test-ota-ui.py`, `test-smb-ui.py`, `test-sgx-ui.py`, `test-bento-reorg.py`) — nie przesuwaj istniejących przycisków w `settings-ui.h`, bo testy klikają w konkretne współrzędne `(x, y)`.
