# PD10 v32.6-r3 — Wi-Fi, zdjęcia, MP3 i przekazanie karty SD

## Zakres i baza

Zmiany przygotowano na `rocky57/Mtk` z commita
`cf215ad5bc3a74d7f56fa498ac40c7f1269d3cc0` (v32.6-r2).
Porównano treść aktywnych źródeł z obiektami Git tej rewizji, niezależnie od
starszego HEAD lokalnego katalogu roboczego. Aktualizacja Termux sprawdza
sumę i tryb każdego modyfikowanego pliku przed pierwszym zapisem.

Nowa rewizja runtime: `RUNTIME_REVISION=v32.6-r3`.
Wersja główna obrazu i ścieżki cache pozostają v32.6. Recovery nadal ma
jeden plik IMG i ten sam limit 6 291 456 bajtów. Weryfikacja rzeczywistego
rozmiaru, formatu MTK i zawartości initramfs pozostaje obowiązkowa w builderze.

## Co pokazują dwa nowe logi sprzętowe

| Plik użytkownika | Bajty | SHA-256 |
| --- | ---: | --- |
| `PD10-USB-20261213-223027.log` | 663629 | `2fd2877faa43be73bb5220f5a8c088a9fc1abecf4264f9b2d8a0d374356fab78` |
| `PD10-USB-20261213-223251.log` | 686973 | `27fb8a9c2043b11195c2d146b0068f2f43c769188933660d6da18f284fd22c88` |

Oba pochodzą z r2. Zachowane zrzuty kernela i późniejsze odczyty tych
samych plików powtarzają informacje; nie są osobnymi próbami sprzętu.

* SD: `READ_MULTI=1`, `SD_FIRST_FAILURE=none`,
  `SD_STOP_OOR_IGNORED count=2 last_resp=80000b00` w obu logach.
  Drugi pokazuje zegar odczytu 9 850 000 Hz. Pierwszy pokazuje 985 000 Hz
  przy aktywnym eksporcie RW. Sterownik celowo ma osobny, wolniejszy zegar
  zapisu, więc sam taki odczyt stanu nie dowodzi regresji ani fallbacku.
  Logi potwierdzają zastosowanie poprawki CMD12 na sprzęcie, lecz nie są
  pomiarem MB/s ani długotrwałym testem integralności karty.
* eMMC: odczyt EXT_CSD, dostęp do partycji użytkownika i odczyt 512 bajtów
  kończą się sukcesem. Nie wynika z tego kwalifikacja zapisu ani dowolnego
  obszaru nośnika. r3 nie zmienia taktowania, szerokości magistrali,
  buforów ani zezwoleń zapisu SD/eMMC.
* MT6620: WMT potwierdza patch i STP, a około 20 s pojawia się rzeczywisty
  `wlan0`. Wcześniejszy timeout CMD52 przy inicjalizacji nie uniemożliwił
  tej późniejszej rejestracji. Nie jest on dowodem połączenia radiowego.
* Wi-Fi zatrzymuje się później: każda z pięciu prób WPA kończy się błędem
  parsowania linii 2, kodem 255 i `control_ready=0`.
* Stos ostrzeżenia prowadzi do `wiphy_new_nm`, `net/wireless/core.c:421`.
  To osobny problem kontraktu operacji cfg80211, niezależny od parsera WPA.
* Audio: uruchomiony jest `pd10-audio-diag`, cichy DMA przesuwa się i
  zatrzymuje poprawnie, a `ALSA_PLAYBACK_DEVICES=0`. Sterownik sam raportuje,
  że tor analogowy nie został skonfigurowany.
* Logi r2 nie eksportowały pełnego stanu dekodera zdjęć. Samo
  `PC OWNER / RW` nie rozstrzyga, czy wcześniej załadowano obraz do RAM.

## 1. Wi-Fi: rzeczywisty błąd konfiguracji

`network/build-wifi.sh` buduje WPA z `CONFIG_NO_CONFIG_WRITE=y`.
W tej konfiguracji parser WPA nie rozpoznaje globalnej opcji `update_config`.
Tymczasem serwis r2 zapisywał ją jako dokładnie drugą linię konfiguracji:
`update_config=0`. Odpowiada to numerowi linii i błędowi widocznemu w logach.

r3 generuje konfigurację zgodną z funkcjami zbudowanego programu. Nie
włącza zapisywania haseł na kartę ani eMMC. Ten sam generator można
wykonać jako `wifi-service.sh --print-config`; korzystają z niego serwis
i nowy test prawdziwego parsera, dzięki czemu konfiguracja testowa nie
rozjeżdża się z produkcyjną.

Przed publikacją narzędzi WLAN builder kompiluje parser z faktycznie
pobranych źródeł Debian WPA, z tymi samymi opcjami parsowania. Hostowa
próba nie otwiera radia ani gniazda sterowania. Sprawdza konfigurację
runtime, przykładową sieć WPA2-PSK, odrzucenie starego `update_config=0`
oraz odrzucenie nieznanego pola. Wywołuje również funkcję zapisu i wymaga
odmowy. Hostowe obiekty powstają w oddzielnym katalogu od obiektów ARM.

Lokalnie ten test skompilowano i wykonano na źródłach upstream WPA 2.10
przechowywanych w głównym repozytorium FreeBSD (`releng/14.0`, drzewo
`18781004b1acb97302c8e6541cde4810c4cb110a`). Wszystkie 341 pobranych
plików sprawdzono względem ich identyfikatorów Git blob. Cztery przypadki
przeszły. Weryfikacja parsera pakietu Debiana nastąpi ponownie w Actions
na źródłach rzeczywiście użytych do zbudowania wersji ARM.

Pozostają diagnostyka bez ujawniania haseł, limit prób, kontrola gotowości
interfejsu sterowania i poprawne kończenie procesów z r2. Testy serwisu
obejmują również regresję starej, nieobsługiwanej opcji.

## 2. MT6620: kontrakt szyfrowania i usuwanie klucza

Linux wymaga zestawu operacji kluczy odpowiadającego możliwościom
zgłoszonym przez sterownik. Port usuwał `set_default_key`, ale zostawiał
`add_key` i `del_key`; to wywoływało ostrzeżenie w `wiphy_new_nm`.
Oryginalny callback domyślnego klucza sam nie implementował WEP.

r3 zachowuje wymagany callback z jawnym `-EOPNOTSUPP` i zgłasza obsługiwane
TKIP/CCMP. Nie reklamuje niezaimplementowanych WEP ani klucza AES-CMAC/MFP.
Nieobsługiwane parametry, błędne długości i adresy są odrzucane przed
zmianą stanu sterownika lub wysłaniem komendy. Nie ma funkcji zwracającej
pozorne powodzenie instalacji klucza.

Poprawiono też usuwanie klucza pary: ścieżka vendora nie ustawiała flagi
`IS_UNICAST_KEY` (bit 30), więc komenda mogła opisywać usunięcie klucza
grupowego zamiast PTK. Nowy test kompiluje rzeczywiste funkcje z
przypiętego źródła i sprawdza parametry przekazane do warstwy OID,
w tym negatywne przypadki sprzed poprawki.

To poprawia spójność API i komend kluczy. Nie zastępuje testu skanowania,
uwierzytelnienia WPA2, DHCP i transmisji z prawdziwym punktem dostępowym.
Standardowa ścieżka PTK/GTK stacji WPA2 w WPA 2.10 nie wywołuje operacji
ustawiania klucza domyślnego, więc jawna odmowa nieobsługiwanej operacji
nie blokuje tej ścieżki. Pozostaje wcześniejsze ograniczenie przekazywania
`params->seq` do firmware: testy granicy callback–OID nie potwierdzają
liczników replay ani całego mechanizmu rekey w firmware.

## 3. Karta po wysunięciu na komputerze

W r2 zarówno nieudany eksport, jak i prawidłowe wysunięcie przez hosta
kończyły w gałęzi `PC WAIT / NO LOCAL SCAN`, dopóki USB pozostawało
skonfigurowane. Dlatego poprawnie wysunięta karta nie wracała do
skanowania zdjęć i muzyki.

r3 rozróżnia pomyślne zwolnienie wcześniej podłączonego LUN od błędu
eksportu. Powrót do mediów następuje dopiero po potwierdzeniu pustego
LUN, opróżnieniu zapisów i ponownym zamknięciu bramki zapisu. Montowanie
lokalne pozostaje tylko do odczytu. Nieudana operacja odzyskania karty
nie uruchamia skanera. Zawieszenie lub reset USB samo w sobie nie jest
uznawane za fizyczne odłączenie.

Potwierdzenie podłączenia jest zerowane przed każdą kolejną próbą eksportu
i ustawiane dopiero po jej sukcesie. Poprzedni udany eject nie może więc
zezwolić na lokalny odczyt po późniejszym nieudanym podłączeniu. Siedem
scenariuszy rzeczywistej głównej pętli obejmuje również ponowne podłączenie
kabla i opóźnione sprzątanie po nieudanym eksporcie.

W trakcie używania karty przez PC można nadal wyświetlać poprzednią,
kompletną klatkę z RAM. Tablet nie czyta wówczas równolegle systemu
plików, na którym komputer ma prawo zapisu.

## 4. Zdjęcia i tryb nocny

**Korekta wcześniejszego opisu:** kod r2 już obsługiwał JPG/JPEG.
PPM był wewnętrznym formatem gotowej klatki w RAM, a nie jedynym
formatem wejściowym użytkownika. Marker `PD10-LOG.OK` jest wymagany do
zezwolenia na eksport RW; nie jest warunkiem lokalnego odczytu zdjęć.

r3 obejmuje:

* JPEG i PNG dekodowane na tablecie, bez ręcznego konwertowania do PPM.
* Orientację EXIF 1–8 w JPG; skalowanie z zachowaniem proporcji i
  przygotowanie stałej klatki 1024×600 dla istniejącego renderera.
* Obsługę przygotowanych plików PPM P6 jako zgodność wstecz.
* Ograniczenia rozmiaru wejścia i obrazu, sprawdzanie nagłówków oraz
  odrzucanie niekompletnego dekodowania. Uszkodzony plik nie zastępuje
  ostatniej dobrej klatki. Publikacja następuje przez atomową zmianę nazwy.
* Oddzielenie wstępnej próby dekodowania MP3 od wczytywania pierwszego
  zdjęcia. Wolny utwór nie zatrzymuje pierwszego obrazu na kilkadziesiąt sekund.
* Jawne sterowanie AUTO / DAY / NIGHT i podglądem zdjęcia. W AUTO
  harmonogram nocny nadal wymaga wiarygodnego zegara; zegar szacowany
  z czasu kompilacji nie narzuca automatycznie nocy.
* Status skanowania, formatu, błędów dekodowania, ostatniej klatki w RAM
  i powodu jej wyświetlenia/ukrycia, dostępny także przez USB CDC.

Zalecane miejsce: `TabletOS-photos` w głównym katalogu karty FAT.
Czytane są także sam katalog główny, `Pictures`, `DCIM` i `DCIM/Camera`.
Skanowanie nie jest rekurencyjne; pliki mają leżeć bezpośrednio w jednym
z tych folderów. Można zachować spacje w nazwach.

Limity dekodera: plik do 32 MiB, wymiar do 8192 pikseli; JPEG do
32 milionów pikseli, PNG do 16 milionów. Są to granice pracy na małym
urządzeniu, a nie deklaracja obsługi wszystkich odmian formatów.
HEIC, WebP i pliki aparatu RAW nie są nowymi formatami runtime tej poprawki.
Pomocnicza konwersja na komputerze pozostaje dostępna.

## 5. MP3: co naprawiono i co nadal blokuje głośnik

Zalecane miejsce: `TabletOS-music` w głównym katalogu karty. Ten alias
jest dodany w r3. Wcześniejsze działające ścieżki pozostają: katalog
główny, `Music` oraz `TabletOS-audio`. MP3 nie wymaga konwersji do PPM.

Wykrywanie plików, wynik dekodowania i dostępność PCM mają oddzielne
stany. Brak ALSA nie jest już prezentowany jako gotowość do grania.
Zatrzymanie odtwarzania podczas oddawania karty komputerowi jest
anulowaniem, a nie fałszywym błędem dekodera. Rzeczywiste błędy PCM,
brak postępu, błędna liczba ramek i nieudane odzyskanie po underrunie
pozostają błędami. Odtwarzacz czeka na zakończenie swoich procesów
przed zwolnieniem lokalnego dostępu do karty.

Actions wcześniej bezwarunkowo ustawiał `PD10_AUDIO_NATIVE=0`.
Obie ścieżki budowania używają teraz domyślnie `auto`, tak samo jak
lokalny builder; jawne 0 lub 1 nadal działa. `auto` korzysta wyłącznie
z istniejącego profilu, który przejdzie dotychczasową walidację.

**W dostępnych danych nie ma jeszcze aktywnego profilu toru analogowego.**
Sprawdzono ponownie pięć plików `audio-playing-*.txt`: każdy jest
bajtowo identyczny z `audio-idle.txt` (SHA-256
`450a098ce0b04cc803927f977b37fd4e21115f5ee7d8e0ba40c150b4e0ef6a9b`).
We wszystkich `AFE_DAC_CON0`, `AFE_DL1_BASE`, `AFE_DL1_CUR`,
`AFE_DL1_END` i `Audio_on` są zerowe. Dodatkowy zapis stanu strumienia
zawierał błąd `grep: not found`, więc nie potwierdza aktywnego odtwarzania.

Przejrzano również przypięty kod oryginalnego sterownika. Vendorowa
funkcja `LouderSPKSound()` uruchamia wewnętrzny generator tonu, a nie
udokumentowany przez te przechwycenia tor DL1. Nie użyto jej wartości
jako zmyślonego aktywnego profilu PCM. Aktualizacja nie oznacza jeszcze
działającego głośnika. Sam `MP3 DECODE PASS`, przesuwający się DMA ani
obecność węzła PCM nie stanowią dowodu słyszalnego wyjścia.

## 6. Diagnostyka, Actions i cache

CDC eksportuje teraz również `audio-state.txt`, `photo-status.txt`,
`photo-state.txt`, `photo-display.txt` oraz ostatni błąd dekodera zdjęć.
Stan sterowników odróżnia moduł natywnego audio obecny w obrazie,
moduł faktycznie załadowany, moduł diagnostyczny i urządzenie PCM używane
przez odtwarzacz. Dane konfiguracyjne Wi-Fi i hasła nie są eksportowane.

Do toolchaina ARM dodano statyczne libpng i zlib. Cache binarnego
odtwarzacza uwzględnia wszystkie jego nagłówki, w tym dekoder zdjęć.
Cache narzędzi WLAN uwzględnia generator konfiguracji i test parsera.
Lokalne obrazy Podmana sprawdzane są po etykietach rewizji funkcji.
Zachowano identyczny pomocnik bazowego toolchaina, aby zmiana samych
multimediów nie unieważniła klucza cache oryginalnej bazy v30.11.

Pierwszy build nowego toolchaina musi dodać PNG i wykonać nowy test WPA;
następne używają nowego cache. Cztery bramki startu Linux/QEMU oraz
dotychczasowe testy modelu MSDC/MT6620 pozostają w workflow.

## 7. Walidacja i granice wyniku

Zestawy dotyczące tej aktualizacji sprawdzają rzeczywiste funkcje
produkcyjne: generator i cykl życia WPA, komendy kluczy vendora,
dekodowanie JPEG/PNG/PPM, politykę wyświetlania, własność karty,
zatrzymywanie procesów multimediów, zapis PCM i raportowanie przez CDC.
Testy obsługi błędów wymagają błędu, a nie pozornego sukcesu.

Weryfikacja kodu wyjętego z samodzielnego skryptu:

* **21 z 22 poleceń testowych: PASS.** Obejmują produkcyjne funkcje
  i modele hostowe; nie oznacza to 21 uruchomień kernela.
* **Jedna bramka lokalnie BLOCKED:** procesowe przypadki
  `emulation/qemu/tests/test-qtest-runner.py` wymagają gniazd AF_UNIX,
  których środowisko wykonawcze odmawia z `Operation not permitted`.
  Część parsera i siedem kontroli cleanup bez gniazd przeszły. Cała bramka
  pozostaje obowiązkowa przed pushem w Termuksie i w Actions; nie została
  zamieniona na sukces ani pominięta w skrypcie użytkownika.
* W zaliczonych zestawach są **14 testów mediów, 18 grup PCM/MP3,
  12 testów rzeczywistego workera Wi-Fi i 7 scenariuszy głównej pętli
  przekazywania SD**. Dekodowanie używa rzeczywistych bibliotek JPEG,
  PNG i mpg123; brak urządzenia PCM nie jest zastępowany dowodem dźwięku.
* Niezależnie zaliczono cztery przypadki rzeczywistego parsera WPA 2.10
  opisane w sekcji 1, oraz transformację pełnego przypiętego źródła MT6620.
* **19 grup kontroli aktualizatora: PASS** — zakres plików i sumy,
  ponowne nakładanie, odmowa konfliktów, rollback, brak publikacji po
  nieudanym teście i ponowienie odrzuconego pusha. Operacje Git wykonano
  na prywatnym lokalnym remote; logowanie, instalacja pakietów i wywołania
  testów są zastępowane kontrolowanymi atrapami tylko w tych testach
  przepływu aktualizatora. Rzeczywiste testy kodu wykonano osobno na
  plikach wyjętych z paczki, jak podano wyżej.

Kompilacja ARM, rzeczywisty limit Recovery i nowe uruchomienia QEMU
są osobnymi etapami Actions po pushu. Nie wykonano ich lokalnie.
Hostowe testy modelu nie potwierdzają zachowania RF, współpracy
z routerem ani toru głośnika.

## 8. Użycie

Uruchom samodzielny skrypt `Update-Mtk-v32.6-r3-Termux.sh` przez `bash`.
Użyje osobnego katalogu pod `$HOME/Mtk-updates`, sprawdzi bazę, zastosuje
zmiany, wykona testy i zwykły push do `rocky57/Mtk/main`.
Nie zmienia istniejącego roboczego checkoutu i nie używa force-push.
Po błędzie podaje katalog i polecenie `--resume`; możliwe jest również
lokalne `--apply-only`, bez instalowania pakietów, logowania i pusha.

W Actions wybierz Recovery `current` z nowego commita. Po wgraniu
potwierdzeniem wersji jest `RUNTIME_REVISION=v32.6-r3` w nowym logu.
Skopiuj próbny JPG/PNG do `TabletOS-photos`, MP3 do `TabletOS-music`,
następnie wysuń dysk na komputerze lub odłącz USB po zakończonych zapisach.
Wybór `MODE: DAY` i `SHOW PHOTO` pozwala sprawdzić obraz niezależnie od harmonogramu nocnego.

## Źródła techniczne

* Baza projektu: <https://github.com/rocky57/Mtk/commit/cf215ad5bc3a74d7f56fa498ac40c7f1269d3cc0>.
* MT6620 vendor: <https://github.com/MediaTek-Connectivity/mt6620/tree/ebc1b2bf704c79438b277c673d411fc6258be6a6>.
* Sprawdzenie kontraktu wiphy: <https://github.com/torvalds/linux/blob/v5.19/net/wireless/core.c>.
* Semantyka ioctl PCM: <https://github.com/torvalds/linux/blob/v5.19/sound/core/pcm_native.c>.
* Oryginalne audio MT6575: <https://github.com/Demeterp/w732_kernel_src/blob/7fc283d1e0b00d51748c824ed7f311609211d8fe/mediatek/platform/mt6575/kernel/drivers/sound/auddrv_kernel_driver.c>.
* WPA budowane z uwierzytelnionych źródeł pakietu Debian `wpa`; test
  `network/test-wpa-config.py` wykonuje parser tego samego pobranego źródła.
* Źródła parsera użyte do lokalnej walidacji:
  <https://github.com/freebsd/freebsd-src/tree/releng/14.0/contrib/wpa>.
* Oryginały logów i prywatnych przechwyceń stock są danymi użytkownika;
  ich surowa zawartość nie została dodana do publicznego repozytorium.
