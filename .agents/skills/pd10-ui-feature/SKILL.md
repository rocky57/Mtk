---
name: pd10-ui-feature
description: >-
  Projektuje, implementuje i weryfikuje zmiany w UI Nano Home oraz nowe
  funkcjonalności userspace na PD10 (np. panele dotykowe, budzik, wysyłka
  logów do lokalizacji sieciowej / HTTP / Git API, panel LAN, ustawienia,
  multimedia). Użyj tego skilla przy dodawaniu lub modyfikowaniu funkcji UI
  i aplikacji w current/payload/home/, current/payload/nanonet/ lub
  current/payload/media/ (nie do bring-upu sterowników kernela — tam użyj
  port-diagnose i port-patch).
---

# PD10 UI & Feature Workflow (Nano Home / NanoNet)

Ten skill prowadzi przez dodawanie zmian w interfejsie Nano Home i nowych
funkcjonalności użytkowych na tablecie PD10 (MT6575, ARMv7, Linux 5.19)
z zachowaniem kontraktów bezpieczeństwa, budzika offline i limitu obrazu
Recovery (`6 291 456 B`).

Przed rozpoczęciem przeczytaj `AGENTS.md`, `docs/COPILOT-QUALITY-GATE-PL.md`
oraz mapę architektury w
[references/architecture-and-contracts.md](./references/architecture-and-contracts.md).

## Krok 1 — Ustal zakres i rozdziel UI od pracy w tle
1. Sprawdź stan repo (`git status --short`, `git rev-parse --short HEAD`).
2. Wskaż właściwą warstwę dla zmiany:
   * **UI / ekran 1024×600 / dotyk / przyciski:** `current/payload/home/`
     (`nano-home.c`, `*-ui.h`, `hardware-keys.h`, `touch-filter.h`).
   * **Sieć / HTTP / TLS / API / budzik / panel LAN:** `current/payload/nanonet/`
     (`nano-net.c`, `tls.h`, `rtc-sync.h`, `music-native.h`).
   * **Audio / zdjęcia / PCM:** `current/payload/media/` (`pd10-media.c`, `pd10-pcm-*.h`).
   * **Start usług / eksport SD:** `current/payload/init`, `current/payload/usb-storage.sh`.
3. **Nigdy nie wykonuj blokującego I/O ani sieci w pętli UI lub budzika.**
   Operacje sieciowe (np. wysyłka logów na serwer LAN/WebDAV/HTTP lub push do
   Git przez HTTPS API) deleguj do ograniczonego czasowo workera w `nano-net.c`
   lub osobnego procesu potomnego, komunikując się z UI przez atomowe pliki
   stanu w `/run/pd10/`.

## Krok 2 — Zaprojektuj zmianę zgodnie z kontraktami PD10
1. **UI i dotyk (`home/`):**
   * Rysowanie i hit-testing trzymaj we wspólnym helperze geometrii (jak
     `alarm-touch-ui.h`, `clock-touch-ui.h`, `music-ui.h`), aby strefy dotyku
     zawsze pokrywały się z przyciskami na ekranie.
   * Zachowaj zawijanie UTF-8, granice paneli (1024×600), tryby DAY/NIGHT/AUTO
     oraz działanie fizycznych przycisków.
   * Pokazuj w UI wyłącznie rzeczywisty wynik operacji (z pliku statusu/kodu
     wyjścia) — nigdy nie zgłaszaj sukcesu przed potwierdzeniem zapisu/wysyłki.
2. **Funkcje sieciowe i eksport logów (LAN / chmura / Git push):**
   * Nie dokładaj ciężkich binariów (np. pełnego klienta `git`) do initramfs —
     obraz Recovery ma twardy limit `6 291 456 B`. Do pushu logów do Git używaj
     lekkiego HTTPS REST API (np. GitHub Contents/Gist API) przez istniejący
     stos `mbedTLS` w `nano-net.c`, a dla lokalizacji sieciowych — HTTP/HTTPS
     PUT/POST lub WebDAV z twardym timeoutem i limitem rozmiaru.
   * Wysyłaj wyłącznie pliki z jawnej **białej listy niesekretnych logów**
     (nigdy `nano-home.conf`, `spotify-token`, haseł WPA, prywatnego ICS ani
     tokenów OAuth/Git).
   * Sekrety (np. token PAT do Git, hasło udziału sieciowego) zapisuj tylko przy
     potwierdzonym `PD10_EMMC_STATE=rw` z uprawnieniami `0600` i atomowym
     `tmp + fsync + rename` (w Recovery tylko w RAM z jawnym statusem w UI).
     Nigdy nie wypisuj ich do logów, statusu ani odpowiedzi HTTP.
   * Ogranicz równoległość (maks. 1 aktywne zadanie), dodaj deadline
     monotoniczny, obsługę anulowania, `waitpid`/reap potomków i sprzątanie po
     błędzie.
3. **Budzik i PCM:**
   * Budzik offline ma bezwzględny priorytet — musi zadzwonić bez Wi-Fi, SD
     i Internetu. Nowe funkcje sieciowe, UI i logowania nie mogą blokować
     harmonogramu, drzemki, `STOP` ani blokady właściciela PCM.
4. **Karta SD i USB:**
   * Nie montuj ani nie zapisuj na `/mnt/logcard` bezpośrednio z aplikacji UI
     lub sieci — wyłącznym właścicielem karty SD jest `usb-storage.sh`.

## Krok 3 — Implementacja i integracja z builderem
1. Wprowadź zmiany w `current/payload/` (zachowując statyczną kompilację ARM
   `-static -Os -Wall -Wextra -Werror` bez nowych zależności runtime).
2. Jeśli dodałeś nowe pliki `.c`/`.h` lub skrypty:
   * sprawdź wzorce zależności w `current/payload/rebuild.sh` (np. `home/*.h`,
     `nanonet/*.h`) oraz `current/payload/prepare.py`,
   * dopisz nowe testy hosta do `tools/pd10-quality.py` (i w razie potrzeby do
     `current/wrapper.sh.in --self-test`).
3. Napisz testy regresji zachowania (nie tylko wyszukiwanie tekstu):
   * happy path + błędy sieci/timeout/401/403/500,
   * brak wycieku sekretów do logów/statusu,
   * granice rozmiaru, odrzucanie symlinków i path traversal,
   * tryb Recovery RAM vs trwały zapis `rw`,
   * zgodność hit-testów UI i brak blokowania budzika/PCM.

## Krok 4 — Weryfikacja i uczciwy raport
1. Uruchom testy zmienionego obszaru pod `gcc` i `clang`, np.:
   * UI/klawisze/budzik: `python3 current/payload/home/test-alarm-ui.py`,
     `python3 current/payload/home/test-music-ui.py`,
     `python3 current/payload/home/test-hardware-keys.py`,
     `python3 current/payload/home/test-wifi-persist.py`
   * Sieć/NanoNet: `NANO_TEST_TLS=mbedtls python3 current/payload/nanonet/test-net.py`,
     `python3 current/payload/nanonet/test-rtc-sync.py`
   * PCM/SD: `python3 current/payload/media/test-pcm-owner.py`,
     `python3 current/payload/storage/test-storage.py`
2. Uruchom obowiązkową bramkę: `python3 tools/pd10-quality.py` (na Linuxie/CI
   również build ARM eMMC + Recovery i kontrolę rozmiaru `<= 6 291 456 B`).
3. W odpowiedzi końcowej podaj: co zmieniono i dlaczego, listę plików, dokładny
   commit, wyniki `PASS`/`FAIL`/`NOT RUN` (oddzielając testy hosta od testu na
   fizycznym PD10) oraz sposób sprawdzenia na urządzeniu.
