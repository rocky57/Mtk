# PD10 v32.12 — Spotify na tablecie, logi SD i próby audio

Data: 2026-12-15. Repozytorium: `rocky57/Mtk`.

Baza aktualizacji: **`8b8ab91b75e809cfc95370573c48cd80265dce42`**.
To scalony main z wcześniejszymi zmianami P0–P3, natywnym PCM,
poprawkami OAuth, publikacji statusu Spotify i wyłącznego zapisu na SD.
Każdy stary blob objęty nowym patchem jest porównywany z drzewem tej
konkretnej rewizji GitHub podczas pakowania.

## Stan i zakres

Zmiany źródeł są przygotowane do zbudowania i testu na PD10.
**Firmware pozostaje NOT READY do scalenia i flashowania do czasu przejścia
wymaganych bramek CI dla nowego commita. Słyszalne audio nie jest potwierdzone.**

Ta wersja zawiera naprawę wykazanej zależności eksportera SD, kompletny
natywny przepływ sterowania Spotify/wyboru Cast oraz poprawki obsługi błędów
i prób audio. Nie uznaje samej obecności ALSA, ACK usługi lub testu hosta za
dowód, że fizyczny głośnik już gra.

Źródłem wersji jest `current/payload/runtime-version`: **v32.12**.
Historyczne nazwy wrappera i bazowego artefaktu pozostają zgodne z istniejącym
builderem. Rzeczywistą wersję obrazu sprawdza się w `RUNTIME_REVISION`.

## Ustalenia z dostarczonego logu

Analizowany plik: `PD10-USB-20261215-185154.log`, 1 098 468 bajtów.
SHA-256:
`41dc59f1e220a13b878c324e2ff40bafe1f5cd69697e48c7f601a068875f7e3f`.
Surowy log użytkownika i jego prywatna konfiguracja nie są dołączane do repo.

| Obserwacja | Wniosek |
| --- | --- |
| `cksum: applet not found` oraz `SD AUDIO LOG V2 WAIT LOG READ FAILED` | Eksporter zatrzymuje się przed próbą zapisu na SD, ponieważ docelowy BusyBox nie zawiera wywoływanego appletu. |
| `ALSA_PLAYBACK_DEVICES=1`, `PCM_ROUTE_READY=1`, moduł `pd10-audio-native` związany z urządzeniem | Urządzenie PCM jest zarejestrowane. Komunikat UI o jego braku nie opisuje rzeczywistej awarii. |
| `Tone PCM unavailable: Input/output error` | Lokalny test PCM nie przeszedł inicjalizacji. |
| `Speaker test failed: Input/output error` | Również odrębny generator sprzętowy zgłasza błąd. |

Stary log nie zawiera rejestru ani etapu powodującego EIO. Obie ścieżki
korzystają z inicjalizacji wzmacniacza, zegara oraz analogu; wspólna awaria
jest uzasadnioną hipotezą, a nie ustaloną pojedynczą przyczyną ciszy.

## 1. Logi SD

`usb-storage.sh` nie korzysta już z `cksum` ani zastępczego, niezweryfikowanego
narzędzia skrótów. Używa ograniczonych tekstowych snapshotów w RAM i operacji
powłoki, a listę pozostałych wymaganych appletów sprawdza jawnie.

- Maksymalnie 64 KiB na plik ze stałej whitelisty, odczyt i ponowienie co
  najmniej co 15 sekund.
- Kopiowana jest dokładnie ta prywatna kopia RAM, którą porównano. Kolejny
  test nie może pozostawić pustej kopii na SD jako pozornie aktualnej.
- Powrót karty po sesji USB unieważnia cache eksportu: komputer mógł usunąć
  wcześniejsze pliki.
- Zachowane są marker `PD10-LOG.OK`, zawartość `PD10-LOG-CARD`, CID,
  pusty LUN, wyłączność nośnika, krótka transakcja RW, synchronizacja,
  zamknięcie bramki zapisu i powrót do RO.
- Status `SD AUDIO LOG V3` podaje liczbę zapisanych plików lub konkretną
  przeszkodę, np. podłączone USB, brak markera, błąd narzędzia lub montowania.
- Dodatkowo eksportowane są wynik zakończenia próby oraz obserwacje użytkownika.
  Tokeny Spotify, prywatna konfiguracja, wyszukiwania i playlisty nie należą
  do whitelisty.

### Jak sprawdzić zapis

Na karcie musi pozostać plik `PD10-LOG.OK` zawierający `PD10-LOG-CARD`.
Po próbie audio odłącz połączenie danych USB i pozostaw tablet uruchomiony
co najmniej 15 sekund. Stan eksportu jest widoczny na dole ekranu testów audio.
Po ponownym podłączeniu odczytaj katalog **`PD10-Logs`** na SD.

Nie należy zapisywać lokalnie na karcie udostępnionej jednocześnie komputerowi.
Eksporter sam czeka na odzyskanie wyłączności i nie wymaga formatowania karty.

## 2. Spotify obsługiwane z ekranu PD10

Po istniejącym logowaniu przejdź do **Muzyka → Spotify Connect**.

1. **URZĄDZENIA** pobiera realne urządzenia konta. Dotknięcie odbiornika
   wykonuje transfer bez automatycznego rozpoczęcia odtwarzania i zapisuje wybór.
2. **PLAYLISTY** pobiera listę playlist. Dotknięcie wiersza otwiera utwory;
   osobny przycisk **GRAJ** uruchamia całą playlistę.
3. Dotknięcie utworu z playlisty odtwarza go z właściwym kontekstem i pozycją.
   Są strony listy oraz ponowienie po błędzie.
4. **POLUBIONE** udostępnia zapisane utwory.
5. **SZUKAJ** otwiera klawiaturę, również z polskimi znakami. Dostępne są
   utwory, albumy i wykonawcy. Album otwiera utwory, wykonawca — albumy.
6. GRAJ/WZNÓW, PAUZA, POPRZEDNI, NASTĘPNY, głośność i aktualny stan działają
   z tabletu. Stan odtwarzania odświeża się również okresowo, gdy ekran jest otwarty.

Interfejs korzysta z istniejącego zapisanego tokenu i jego odświeżania.
Codzienny wybór urządzenia i muzyki nie wymaga ręcznego kopiowania identyfikatorów
ani obsługi panelu WWW. Początkowa autoryzacja nadal korzysta z istniejącego OAuth.
W Recovery/RAM ustawienia i token mają dotychczasową trwałość tylko tego
uruchomienia; trwały zapis pomiędzy restartami wymaga istniejącego,
zweryfikowanego stanu eMMC `rw`. Aktualizacja nie przenosi sekretów na SD.

### Spotify Connect a Google Cast

Karta **Google Cast** ma osobną listę odbiorników w lokalnej sieci, wybór
urządzenia oraz wysyłanie MP3 z cache, radia, pauzę, wznowienie, STOP i głośność.
Głośność tej muzyki jest przechowywana oddzielnie od głośności budzika.

Spotify pokazuje urządzenia zwrócone przez API Spotify Connect. Samo wykrycie
Chromecasta przez mDNS nie oznacza, że Spotify udostępnia go jako aktywny
odbiornik tego konta. Nie dodano niepotwierdzonego uruchamiania aplikacji
Spotify na dowolnym nieaktywnym odbiorniku Cast. Funkcje sterowania odtwarzaniem
podlegają wymaganiom Premium oraz ograniczeniom konta/aplikacji i urządzenia.

Implementacja korzysta z aktualnego endpointu `/playlists/{id}/items`,
obsługuje pole `item` i zgodne starsze odpowiedzi `track`, a wyszukiwanie
przestrzega limitu 10 wyników oraz granicy offsetu. Nie myli nazwy albumu
z nazwą utworu w zagnieżdżonym JSON.

Oficjalne źródła sprawdzone przy tej zmianie:

- [Spotify — zmiany z grudnia 2026](https://developer.spotify.com/personal/documentation/web-api/references/changes/december-2026)
- [Spotify — dostępne urządzenia](https://developer.spotify.com/personal/documentation/web-api/reference/get-a-users-available-devices)
- [Spotify — elementy playlisty](https://developer.spotify.com/personal/documentation/web-api/reference/get-playlists-items)
- [Spotify — wyszukiwanie](https://developer.spotify.com/personal/documentation/web-api/reference/search)

### Spójność i współbieżność

HOME publikuje prywatne, ograniczone żądania `PD10MUSIC 2`. Każde ma swój
identyfikator. Wyniki są publikowane atomowo, a wybór pozycji odwołuje się
do generacji aktualnego katalogu; UI nie przekazuje dowolnego URL ani polecenia
systemowego. Dane list są kodowane jednoznacznie, walidowane i ograniczone
pamięciowo. Nie ma przykładowych playlist w działającym UI.

Rodzic procesu zapisuje wybór urządzenia dopiero po potwierdzeniu komendy.
Opóźniona odpowiedź nie otwiera porzuconego widoku, a timeout usuwa wyłącznie
własne nieodebrane żądanie. Błędy, nieaktualne listy, niedostępne pozycje,
ograniczenia głośności i brak sieci mają osobne wyniki. Budzik zachowuje
pierwszeństwo; zadania sieciowe są ograniczone czasowo.

## 3. Audio i próby bez ponownego budowania obrazu

W **Muzyka → Lokalne MP3 → Testy dźwięku** dostępne są:

| Przycisk | Co sprawdza |
| --- | --- |
| TON SPRZĘTOWY / 0.5 s | Generator w torze audio, z wyłączonym transferem DL1 PCM i ograniczonym wzmocnieniem. |
| PCM STEREO / 3 s | Istniejący profil 48 kHz/S16 stereo oraz przesył próbek. |
| PCM LEWY / 3 s | Ten sam profil; drugi kanał próbek jest wyzerowany. |
| PCM PRAWY / 3 s | Ten sam profil; pierwszy kanał próbek jest wyzerowany. |
| STOP TESTU | Przerwanie bieżącej próby, z zachowaniem priorytetu budzika. |
| SŁYCHAĆ / CISZA | Zapis jawnej obserwacji użytkownika po zakończonej próbie. |

Nazwy lewy/prawy dotyczą kanałów PCM. Fizyczne połączenie konkretnych głośników
PD10 wymaga odsłuchu. Próby wykorzystują znane ścieżki i istniejącą niską
amplitudę cyfrową; nie wykonują losowego przemiatania napięć, rejestrów PMIC,
częstotliwości zegarów ani nieudokumentowanych profili analogu.

Ponowna kompilacja nie jest potrzebna do przełączania tych prób. Wyniki
umożliwiają rozdzielenie inicjalizacji wspólnego toru, generatora, DMA i kanałów.
Automatyczna detekcja słyszalności nie jest zaimplementowana: poprawne ACK
lub przesunięcie wskaźnika DMA nie zastępuje odpowiedzi użytkownika.

### Naprawy błędów i diagnostyka

`pd10-media` rozdziela teraz brak PCM (`4`), błąd inicjalizacji (`6`),
błąd transferu/drain (`5`), zajętość (`75`) i anulowanie (`130`).
EIO zapisuje etap OPEN, HW_PARAMS, SW_PARAMS lub PREPARE zamiast pozornego
„ALSA PCM device missing”. Budzik nie próbuje ponownie otwierać tej samej
uszkodzonej lub zajętej ścieżki jako tonu awaryjnego; fallback błędu dekodowania
MP3 pozostał.

Sterownik udostępnia tylko do odczytu:

```
/sys/bus/platform/devices/c2071000.audio-diag/audio_diagnostics
```

Zachowuje pierwszy błąd przed rollbackiem, ostatni błąd sprzątania i poprzednią
próbę: etap, operację I2C/MMIO, bank, rejestr, maskę, wartości oczekiwaną i
odczytaną oraz errno. Zatrzaśnięta awaria nie ginie podczas kolejnych prób.
Odczyt tego pliku nie uruchamia zegarów, nie zapisuje rejestrów, nie wywołuje
I2C i nie czyta nieaktywnego ABB. Ograniczona kopia diagnostyki trafia do istniejących logów
PCM, generatora i budzika, a także do diagnostyki USB.

STOP generatora wymaga potwierdzenia wyłączenia jego bitu. Nieudany STOP
wycisza wzmacniacz, zachowuje awarię i blokuje kolejne uruchomienie. Takiej
blokady nie usuwa się zgadywanym zapisem rejestrów.

Porównanie GPL źródeł MT6575 potwierdziło obecny adres ABB `0xd1140000`
oraz `SC_CLK_CON` pod `0xc0006300`, bit 25 — żądanie MD bus.
Poprawiono mylący opis PLL; adresu i wartości bitu nie zmieniono.
Zachowano istniejący czas stabilizacji przed oceną odczytu.
Wartości profilu analogowego i PMIC pozostały oparte na dotychczasowych
źródłach. Pochodzenie, przypięte rewizje i hashe:
`current/payload/native/AUDIO-SOURCE-PROFILE.md`.

**Nie ma jeszcze dowodu, że usunięto sprzętową przyczynę ciszy.** Nowa próba
na PD10 powinna wskazać konkretny wspólny etap zwracający EIO; stary log nie
dawał podstaw do uczciwego wyboru innej konfiguracji rejestrów.

## 4. Walidacja

Końcowy przebieg `python3 tools/pd10-quality.py` wykonano na przygotowanym
drzewie źródeł. **Wszystkie 11 zestawów GCC i 7 pozostałych zestawów przeszły.**
Cała komenda zwróciła jednak kod **1**: jej 11 zadań Clang nie mogło się
wykonać, ponieważ lokalnie nie ma programu `clang`. Nie są przedstawiane
jako zaliczone ani pomijane w konfiguracji CI.

| Kontrola | Wynik lokalny |
| --- | --- |
| Nanonet, GCC/OpenSSL | 33 testy PASS; 251,089 s. Obejmuje zachowanie OAuth, status końcowy workera, alarmy, natywne Spotify, Google Cast, błędy API i zapis wyboru. |
| Rzeczywisty HOME → daemon → testowe API → HOME | 1 pełny test PASS; 20,351 s. Wybór odbiornika, playlista, utwór, polska klawiatura, wyszukiwanie i głośność 37 → 42. |
| HOME i PCM | Testy natywnego UI oraz 28 grup sterowania PCM/MP3 PASS. |
| Sterownik i narzędzie audio | Produkcyjny kod sterownika wykonany na kontrolowanym modelu sprzętu, CLI, błędy I2C/MMIO, opóźniony odczyt, rollback, STOP i diagnostyka PASS. 8 testów profilu źródłowego również PASS. |
| Eksport logów SD | 47 scenariuszy PASS, w tym brak appletu, zmiana źródła podczas kopiowania, symlinki, ponowne podłączenie USB i błędy synchronizacji. |
| Własność SD/eMMC | 7396 przypadków polityki oraz 7 scenariuszy rzeczywistej pętli własności nośnika PASS; sprawdzenia anulowania i timeoutów również PASS. |
| Pozostałe zestawy | RTC, trwałość Wi-Fi, diagnostyka ładowania, usługa sieci, media, walidacja dowodów GPU, profile i wybór audio PASS. |
| `tools/test-ci.py` | 15 testów importera + 12 bootstrapu PASS; kontrola pakowania, nagłówków MTK, SHA1, uszkodzonego/za dużego obrazu oraz cache narzędzi PASS. |
| Składnia i zakres zmian | `git diff --check`, składnia init/USB/rebuild PASS. Bazowe bloby i tryby 21 istniejących plików zgodne z przypiętym main; do paczki wchodzi także 6 nowych plików. |
| Clang | NIE WYKONANO: brak kompilatora; pełna bramka lokalna pozostaje niezaliczona. |
| ARM, mbedTLS i QEMU | NIE WYKONANO w tym środowisku. Wymagane świeże zadania CI dla nowego commita. |
| Fizyczny PD10, SD, konto Spotify i odbiornik Cast | NIE WYKONANO; potrzebne uruchomienie kandydata na urządzeniach. |

Testy używają rzeczywistego kodu C/powłoki z kontrolowanym sprzętem lub
testowym API. Nie oznaczają sprawdzenia fizycznego PD10 ani rzeczywistego
konta Spotify. Lokalna bramka używała GCC i OpenSSL oraz bibliotek mediów
dostępnych na hoście. Nie podmieniano niedostępnego Clang innym kompilatorem.

Obraz o rozmiarze 2 392 064 bajtów użyty przez `test-ci.py` jest historycznym
fixture bazowym. **Nie jest nowo zbudowanym obrazem v32.12 i nie potwierdza,
że nowy obraz zmieści się w Recovery.** To sprawdzi builder ARM i jego limit
6 291 456 bajtów w CI.

Gotowy skrypt zawiera dodatkowo `--self-test`: rzeczywiste nałożenie patcha
na bazowe pliki w osobnym katalogu, weryfikację sum wyników i powtórzenie
aktualizacji. Nie buduje przy tym firmware ani nie dotyka repo użytkownika.

## 5. Jeden skrypt dla Termuxa

Uruchom pobrany skrypt poleceniem `bash` na telefonie/hoście Termux.
Wykorzystuje istniejący updater: wyszukuje `rocky57/Mtk`, pobiera main,
przygotowuje izolowany worktree, nakłada patch z kontrolą sum i tworzy
gałąź oraz draft PR. Zachowuje niezwiązane lokalne zmiany i możliwość wznowienia.

- Standard: `bash Update-Mtk-v32.12-Audio-Spotify-SD-Termux.sh`
- Własna lokalizacja repo: dopisz `--repo "$HOME/Mtk"`.
- Bez push/PR: dopisz `--local`.
- Sam test paczki offline: dopisz `--self-test`.
- Odczyt kompletnego patcha, opisu i manifestu: `--extract NOWY_KATALOG`.

CI obejmuje Quality Gate GCC/Clang, QEMU, eMMC i Recovery. Dla Recovery
obowiązuje niezmienny limit **6 291 456 bajtów** i walidacja nagłówków/integralności.
Skrypt nie scala PR, nie formatuje karty i nie flashuje tabletu. Nie należy
zastępować poprawnego mapowania obrazu surowym adresem zgadniętym ze scatter.
