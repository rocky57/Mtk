# PD10 v32.14 — zegary audio, DMA i odtwarzanie mono

Data: 2026-12-16. Repozytorium: `rocky57/Mtk`.
Baza: `484ba3f5b02ee38f7206711e55f2df296ef4f0d7`, runtime v32.13.
Wersja wynikowa: `current/payload/runtime-version` = **v32.14**.
Historyczne nazwy wrappera i katalogów `v32.6` pozostają zgodne z builderem
i jego cache. Rzeczywistą wersję obrazu określa `RUNTIME_REVISION`.

## Problem i granice dowodów

Na PD10 z jednym głośnikiem użytkownik słyszy brzęczenie podczas lokalnego
MP3 i prób audio; próba lewego kanału pozostaje cicha. Dostępny zrzut
diagnostyczny pokazuje już stan `PHASE=idle`, wyłączony wzmacniacz oraz
zerowe adresy DL1 po przywróceniu rejestrów. Nie opisuje aktywnego strumienia.

Porównanie z aktywną ścieżką GPL kernela 3.0.13 wskazało konkretne braki
zależności zegara i dostępu audio do magistrali. Poprawka usuwa te braki
w kodzie. **Słyszalny wynik wymaga jeszcze próby na fizycznym PD10.**
Surowe logi użytkownika i prywatna konfiguracja nie są publikowane.

## 1. AUDIO_CORE, F26M i dostęp do magistrali

Stary `enable_clock(AUDIO_AFE)` wywołuje `enable_audio_core()`, które
otwiera zarówno AUDIO_CORE, jak i F26M. Dla audio ustawiany jest też WAY_EN.
Dotychczasowy port otwierał tylko AUDIO_CORE.

| Element | Zmiana |
| --- | --- |
| MMSYS2 CG_CLR | Włączenie bit18 AUDIO_CORE oraz bit15 F26M. |
| Potwierdzenie bramek | Ograniczone czasowo oczekiwanie, aż oba bity zgasną w CG_CON. |
| MMSYS2 MM2AXI_CON0 | Następnie ustawienie bit3 WAY_EN z zachowaniem innych bitów i kontrolą odczytu. |
| Mapowanie DT | Aktywny `unified.dts` rozszerza zasób `0xc20c0300` z `0xc` do `0x104` bajtów. |
| Nieaktualny DT | Za krótkie mapowanie kończy się błędem przed uruchomieniem sekwencji audio. |

MM2AXI_CON0 leży pod fizycznym adresem `0xc20c0400`. Ponieważ zasób zaczyna
się przy CG_CON pod `0xc20c0300`, offset względem wskaźnika `c->mm2` wynosi
`0x100`. Fixture `fixture/pd10-graphics-clocks.dtsi` pozostaje niezmieniony:
jest kontraktem bazowego buildera, a właściwe rozszerzenie wykonuje aktywny DT.

Nowa funkcja w `module/pd10-audio-clocks.h` jest używana przez rzeczywisty
clock provider i przez test wykonujący produkcyjny kod z modelem MMIO.
Zachowano istniejącą politykę współdzielonych zegarów po `unprepare`.

Źródła GPL, przypięta rewizja
`4Fwolf/gs202-kernel-3.0.13@29337a97a71535fac5e0d31b5c862e2e76a7bc5b`:

- [Clock manager: enable_audio_core, enable_clock_internal i WAY_EN](https://github.com/4Fwolf/gs202-kernel-3.0.13/blob/29337a97a71535fac5e0d31b5c862e2e76a7bc5b/mediatek/platform/mt6575/kernel/core/mt6575_clock_manager.c).
- [Numery zegarów i adresy MMSYS2](https://github.com/4Fwolf/gs202-kernel-3.0.13/blob/29337a97a71535fac5e0d31b5c862e2e76a7bc5b/mediatek/platform/mt6575/kernel/core/include/mach/mt6575_clock_manager.h).
- [AudDrv_Clk_On i aktywna gałąź USE_PM_API](https://github.com/4Fwolf/gs202-kernel-3.0.13/blob/29337a97a71535fac5e0d31b5c862e2e76a7bc5b/mediatek/platform/mt6575/kernel/drivers/sound/auddrv_kernel_driver.c).

Nie rozszerzono maski AUDIO_TOP na podstawie nieaktywnej gałęzi `#else`.
Nie przywrócono zarezerwowanego rejestru AFE `+0x100`. W starym sterowniku
istnieje także gałąź DMA ze zwykłego RAM, a generator sprzętowy omija DL1;
dotychczasowe dowody nie uzasadniają uznania braku SYSRAM za ustaloną
przyczynę wszystkich zgłoszonych zakłóceń.

## 2. PCM, MP3 i jeden głośnik

Lokalny odtwarzacz miesza stereo do `(L + R) / 2` w typie `int32_t`,
po czym przekazuje identyczne próbki do obu kanałów. Miksowanie odbywa się
przed resamplingiem i dotychczasowym ograniczeniem poziomu muzyki do 25%.
Materiał mono zachowuje poziom; przy wyjściu stereo jest powielany.
Dzięki temu treść obecna tylko w lewym kanale trafia również do wyjścia
obsługującego pojedynczy głośnik. Średnia obniża twardo jednostronny sygnał
o około 6 dB, a składowe przeciwfazowe mogą się znieść.

Dotychczasowy test PCM był pulsującym trójkątem nominalnie 880 Hz.
Nowy test to ciągły sinus z 10 ms narastania i wygaszania, bez obliczeń
zmiennoprzecinkowych na urządzeniu:

| Polecenie `pd10-media` | Oczekiwany sygnał |
| --- | --- |
| `test-tone` | Równy sinus 440 Hz, 20%, 3 sekundy, oba kanały. |
| `test-tone-left` | Ten sam ton tylko w kanale lewym. |
| `test-tone-right` | Ten sam ton tylko w kanale prawym. |
| `test-tone-src2-late`, `test-tone-src2-settled` | Ten sam sinus w istniejących wariantach kolejności SRC2. |
| `test-tone-1000` | Wyższy sinus 1000 Hz, 20%, 3 sekundy. |
| `test-silence` | Dokładnie zerowe próbki PCM przez 3 sekundy. |

Dotychczasowe przyciski testów PCM w HOME uruchamiają nowy sinus. Próby
1000 Hz i zerowych próbek są dodatkowymi komendami konsolowymi. Generator
sprzętowy pozostaje odrębny; nie jest zmieniany na generator PCM.

Budzik zachowuje dotychczasowy puls, narastanie 5–25%, pierwszeństwo i
jednego właściciela PCM. Spotify, Cast, obsługa SD/USB i konfiguracja RTC
nie są zmieniane przez tę poprawkę.

## 3. Poprawne rozliczanie DMA i użyteczna diagnostyka

Wykryto i odtworzono błąd po serii niepoprawnych odczytów DL1_CUR. Zegar
ostatniego odpytywania był przesuwany także wtedy, gdy kursor nie mieścił
się w buforze. Późniejszy poprawny odczyt mógł więc zaakceptować różnicę
modulo po czasie dłuższym niż całe okrążenie bufora.

Osobny znacznik ostatniego poprawnego kursora pozwala odrzucić taki
niejednoznaczny postęp jako XRUN. Krótka przerwa w odczytach nadal może
zostać odzyskana. Nie zmieniono adresów DMA, reguł zatrzymania ani
kwarantanny bufora po niepotwierdzonym STOP.

`AUDIO_DIAG_VERSION=2` zachowuje ostatni aktywny stan również po STOP,
wyciszeniu i odtworzeniu rejestrów:

- Tryb PCM lub generator, numer próby, wariant, stan wzmacniacza i rozmiar bufora.
- Cyfrowe rejestry AFE/DAC/SRC2/gain/routingu i adresy DL1 przed wyłączeniem.
- Liczbę odczytów i zmian kursora, zaobserwowane bajty, czas i największy odstęp.
- Niepoprawne kursory, spóźnione odpytywania, przerwy w obserwacji i XRUN.

Nowa zdrowa próba zeruje dane poprzedniej; próba zablokowana zatrzaśniętą
awarią zachowuje dowody. Nieudany START nie jest oznaczany jako aktywne
odtwarzanie. Odczyt diagnostyki nie wykonuje I2C, nie zmienia rejestrów ani
nie sięga do nieaktywnego ABB. `OUTPUT_AUDIBILITY=UNVERIFIED` pozostaje jawne.

`pd10-media` zapisuje ograniczoną kopię diagnostyki także po zakończeniu
lub anulowaniu odtwarzania. Dane trafiają do istniejących logów audio,
więc eksport SD wykorzystuje dotychczasową ścieżkę i własność nośnika.

## 4. Walidacja

Wykonano pełny lokalny przebieg `python3 tools/pd10-quality.py` przed
publikacją. Testy wykonują produkcyjne funkcje C przy zastąpionych
zewnętrznych interfejsach sprzętu.

| Kontrola lokalna | Wynik |
| --- | --- |
| 12 zestawów GCC w centralnej bramce | PASS, w tym 33 testy usług/alarmów, PCM i sterownik. |
| 7 pozostałych zestawów bez pełnego buildu mediów | PASS: sieć, storage, eksport SD, preflight mediów, walidacja dowodów GPU, profil i resolver audio. |
| `git diff --check` i staged diff | PASS. |
| 12 wariantów Clang | Niewykonane: brak kompilatora; runner poprawnie zgłosił błąd. |
| `media/test-media.py` | Niewykonany build: brak pakietów developerskich libjpeg/libpng/libmpg123. |
| Cały `pd10-quality.py` | Kod 1: powyższe 13 braków środowiska; nie jest oznaczony jako PASS. |
| Spakowany wrapper | Składnia i zgodność rozpakowanych źródeł z v32.14 PASS; pełny `--self-test` zatrzymał się na tych samych bibliotekach mediów. |

Świeże wyniki CI dla konkretnego commita należy odczytać z PR. Wyniki
poprzednich buildów nie są przenoszone na tę zmianę.

- Test zegarów: obie bramki, kolejność przed WAY_EN, błędy odczytu,
  opóźnienie, zachowanie innych bitów, rozmiar mapowania i kontrakt DT.
- PCM: 35 grup w trzech konfiguracjach częstotliwości/poziomu. Sinus jest
  porównywany z niezależnym `sin()`; sprawdzane są też rzeczywiste próbki,
  downmix, cisza, częściowe zapisy i błędy transferu.
- Sterownik: profil źródłowy i testowy live, START/STOP, awarie,
  wrap/stall/invalid/late/cursor-gap, odzyskiwanie i trwałość diagnostyki.
- Zachowanie pierwszeństwa budzika i właściciela PCM.
- Nowy test zegarów jest włączony do centralnej bramki GCC/Clang oraz
  samodzielnego wrappera `--self-test`.

Pełny gate musi zostać oceniony dla nowego commita. Lokalnie nie ma
Clanga, narzędzi ARM/Podman/QEMU ani kompletu nagłówków bibliotek mediów.
Brak narzędzia nie jest wynikiem PASS. CI eMMC i Recovery musi zbudować
nowy kernel, moduły i runtime oraz potwierdzić limit Recovery 6 291 456 B.
Nie wykonano odsłuchu ani pomiarów na fizycznym PD10.

## 5. Aktualizacja i próba na PD10

Aktualizacja wymaga nowego kernela, DT i runtime. Samo podmienienie MP3
lub programu odtwarzacza nie wprowadzi poprawki zegarów. Obowiązują
istniejące ścieżki budowania eMMC i Recovery, z `PD10_AUDIO_NATIVE=source`.
Samodzielny wrapper jest generowany z tych samych źródeł przez
`tools/repack.py current --public`; nie flashuje automatycznie.

Dostępny jest także `Update-Mtk-v32.14-Audio-Termux.sh`, oparty na
dotychczasowym updaterze v32.12. Zawiera patch, bazowe i wynikowe treści
plików oraz sumy SHA256. Wyszukuje repo, tworzy osobny worktree z bieżącego
`origin/main`, sprawdza zgodność bazy, nakłada zmianę i przygotowuje commit.
Standardowe uruchomienie wysyła nową gałąź i otwiera draft PR, po którym
GitHub Actions wykonuje Quality, QEMU, eMMC oraz Recovery.

```sh
bash ~/storage/downloads/Update-Mtk-v32.14-Audio-Termux.sh
```

Tryby istniejącego updatera: `--self-test` sprawdza integralność i rzeczywiste
nakładanie patcha offline, `--local` zachowuje lokalny wynik bez publikacji,
`--repo KATALOG` wskazuje repozytorium, a `--extract NOWY_KATALOG` wypakowuje
materiały do przeglądu. Skrypt nie scala PR ani nie flashuje urządzenia.

Podczas przygotowania tej paczki zapis przez dostępne połączenie GitHub
został odrzucony jako `403 Resource not accessible by integration`.
Dlatego nie opublikowano przez to połączenie gałęzi ani PR i nie uruchomiono
nowych buildów CI. Skrypt Termux publikuje zmianę przy użyciu uprawnień
konta użytkownika na jego hoście; samo przygotowanie paczki nie oznacza
zaliczenia CI.

Po wgraniu nowego obrazu sprawdź `RUNTIME_REVISION=v32.14` i wykonaj:

1. **Muzyka → Lokalne MP3 → Testy dźwięku → PCM stereo**. Oczekiwany jest
   równy ton przez 3 sekundy, zakończony ciszą.
2. **PCM prawy**, a następnie **PCM lewy**. Przy pojedynczym głośniku
   cisza lewego testu nadal może wynikać z fizycznego podłączenia kanału.
3. Ten sam lokalny MP3 z SD: rozpoznawalna muzyka we właściwym tempie,
   poprawny STOP i ponowne rozpoczęcie odtwarzania.
4. Gdy nadal słychać zakłócenia, zachowaj log konkretnej próby. Nowe
   pola `LAST_ACTIVE_*` pozwolą zestawić aktywną konfigurację i postęp
   DMA z odsłuchem. Odczytane bajty nie są automatycznym dowodem dźwięku.

Dodatkowo na konsoli Linuxa PD10 można wykonać
`/bin/pd10-media test-tone-1000` i `/bin/pd10-media test-silence`.
To polecenia urządzenia, a nie Termuxa na telefonie. Test zerowych próbek
powinien pozostawić ciszę mimo otwartego toru PCM; jego brzęczenie wskazuje,
że sam dekoder MP3 nie jest jedynym źródłem objawu.
