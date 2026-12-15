# PD10 — paczka źródeł P0–P3, v32.10

Data przygotowania: 2026-12-15. Baza: `rocky57/Mtk` commit
`fa4a445b475ae6ef653e70106534553002faa282` (runtime v32.9).

To kandydat do przeglądu i kompilacji, z rzeczywistymi zmianami źródeł.
Zakres obejmuje P0–P3, ale nie oznacza zakończenia wszystkich portów sprzętowych.

## Zmiany

### P0 — budzik offline i współdzielenie PCM

- Budzik może korzystać z lokalnego MP3 (`source=3`). Powtarza utwór do STOP
  lub drzemki i zachowuje jednego właściciela PCM między powtórzeniami.
- Brak lub błąd MP3 uruchamia ton awaryjny. Anulowanie sygnałem nie uruchamia
  tonu ponownie; brak urządzenia PCM jest raportowany jako błąd.
- Alarm zachowuje priorytet nad odtwarzaniem muzyki i pracą sieciową.
- Odbiór nagłówków i body HTTP ma wspólny bezwzględny limit 2 s liczony
  zegarem monotonicznym. Klient wysyłający po bajcie nie może bez końca
  opóźniać sprawdzania alarmu.

### P1 — HOME, muzyka, Spotify i RTC

- Oddzielny ekran Music: lokalne Play/Stop, Next MP3, Test Sound.
- Natywne sterowanie skonfigurowanym odbiornikiem Spotify Connect:
  Play selection, Pause, Previous, Next, Refresh playback, Devices,
  Playlists i Saved tracks. Listy mają paginację; UI pokazuje rzeczywiste
  wyniki, status oczekiwania, brak autoryzacji, zajętość i błędy.
- OAuth, wybór odbiornika i URI do odtworzenia nadal konfiguruje się w WWW.
  Nie jest to lokalny dekoder strumieni Spotify ani nowy odbiornik Connect.
- Domyślny redirect OAuth to jawny adres pętli lokalnej; UI objaśnia zgodność
  z adresem zarejestrowanym w Spotify. Dotychczasowa konfiguracja jest zachowana.
- Żądania UI są atomowo publikowane w `music-action`, z prawami 0600.
  Usługa przyjmuje wyłącznie osiem dozwolonych komend, zwykłe pliki właściwego
  właściciela i ograniczoną długość. Nie wykonuje tekstu jako poleceń powłoki.
- Kalendarz ma pełną szerokość karty i tekst 2×; pogoda osobną kartę,
  większą temperaturę i ikonę. Poprawiono zawijanie UTF-8 i granice tekstu.
- NTP zapisuje UTC do RTC przez standardowe ioctl, sprawdza poprawność daty
  oraz odczytuje RTC po zapisie. Tolerancja pominięcia zapisu wynosi ±2 s.
  Status rozróżnia czas systemowy od potwierdzonego zapisu do RTC.

### P2 — ładowarka NCP1851

- `POWER_SUPPLY_PROP_HEALTH` korzysta wyłącznie z dozwolonych rejestrów sense
  0x08 i 0x09. `VBAT_OV` oznacza OVERVOLTAGE, `TSD` oznacza OVERHEAT ładowarki.
- Pozostałe przypadki zwracają UNKNOWN. Nie wyprowadza się GOOD/COLD z NTC
  bez potwierdzenia połączeń i polaryzacji konkretnej płyty.
- Błąd I²C jest propagowany. Nie dodano zapisów ani odczytów banków IRQ
  kasujących zdarzenia. Źródła mapy bitów są w `gpu/STOCK-EVIDENCE-PL.md`.

### P3 — rzeczywiste pliki stock do integracji GPU i audio

- Opcjonalny `current/payload/gpu/collect-stock-evidence.py` kopiuje rzeczywiste
  pliki EGL/GLES/PVR i audio z rozpakowanego systemu albo autoryzowanego ADB.
- Raport obejmuje SHA256, ELF/ARM/EABI, zależności DT_NEEDED, braki i konflikty.
  Pliki są prywatne, poza checkoutami Git. Kolektor nie wykonuje pobranych
  binariów, nie korzysta z `ldd` i nie zapisuje rejestrów.
- Opcja `--audio` korzysta z istniejącego walidatora aktywnego profilu audio.
  Profil powstaje tylko z prawidłowych danych i nie jest instalowany automatycznie.
- Szczegóły użycia: `current/payload/gpu/STOCK-EVIDENCE-PL.md`.

## Co pozostaje otwarte

- Fizyczny PCM i analogowe wyjście audio: ostatni przejrzany fragment logu
  urządzenia v32.9 raportował `PCM=missing` i brak soundcard. Logika budzika
  nie zastępuje brakującego sterownika ani zweryfikowanego profilu analogowego.
- Zapis RTC po NTP wymaga sprawdzenia na PD10, również po pełnym odłączeniu
  zasilania; test ioctl na hoście tego nie potwierdza.
- DVFS, pełne zarządzanie energią, Bluetooth/BlueZ oraz pełny port SGX Services
  i zgodne userspace EGL/GLES nie są ukończone w tej paczce.
- Kolektor nie oznacza portu SGX jako działającego. Zgodność binariów stock
  z jądrem 5.19 oraz konkretnym wariantem urządzenia pozostaje UNVERIFIED.

## Weryfikacja

Przeprowadzono na hoście z GCC: testy sieci/OAuth/IPC/alarmu (20), RTC,
właściciela PCM, I/O PCM/MP3 (25 grup), HOME Music, istniejące testy Wi-Fi
oraz media (20; rzeczywiste biblioteki JPEG/PNG/mpg123), dekoder NCP1851,
kolektor stock (8). HOME dodatkowo przeszedł ASan i UBSan; LeakSanitizer
był wyłączony z powodu ograniczeń środowiska.

Testy API/RTC/ADB wykorzystują kontrolowane odpowiedzi i atrapy. Nie są
potwierdzeniem działania rzeczywistego Spotify, sprzętu ani ABI stock.
Testy właściciela PCM uruchamiają rzeczywiste procesy i blokady plików.

Centralny `tools/pd10-quality.py` obejmuje nowe testy przy GCC i Clang oraz
kolektor stock. Pełne lokalne uruchomienie zwróciło kod 1: brak Clang
uniemożliwił siedem wariantów testów, a domyślne wyszukiwanie przez
pkg-config nie znalazło pakietów developerskich JPEG/PNG/mpg123.
Testy media uruchomione osobno z jawnymi ścieżkami do rzeczywistych
nagłówków i bibliotek przeszły (20/20). Wszystkie pozostałe zestawy GCC,
network, storage i kolektor przeszły. Nie jest to PASS pełnej bramki;
pełny gate musi przejść w CI.
Kompilacja ARM, QEMU, obrazy eMMC i Recovery oraz test sprzętowy są
wymagane przed uznaniem kandydata za gotowy do wdrożenia.

## Skrypt Termux

`Update-Mtk-P0-P3-Termux.sh` zawiera całą paczkę wraz z bazowymi treściami
plików i sumami SHA256. Wyszukuje repozytorium lub klonuje je do `~/Mtk`.
Tworzy osobny worktree i gałąź od aktualnego `origin/main`, sprawdzając
zgodność historii z podaną bazą. Próbuje zwykłego patcha, następnie merge
trójstronnego; konflikt pozostawia do rozwiązania w osobnym worktree.

Domyślne uruchomienie tworzy commit, wysyła nową gałąź i otwiera draft PR.
`--local` kończy po lokalnym commicie; `--repo ŚCIEŻKA` wybiera repo,
`--self-test` sprawdza rzeczywiste zastosowanie i powtórzenie patcha offline,
a `--extract KATALOG` wypakowuje patch do nowego katalogu.
Skrypt nie scala PR, nie flashuje urządzenia i nie zmienia bieżącego checkoutu.
Istniejące workflow PR uruchamiają wymagane bramki i kompilacje.
