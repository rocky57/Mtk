# Mtk / PD10 — obowiązkowa bramka jakości i code review

Wersja zasad: PR3-v1. Źródło: przeglądy PR #2 i #3 oraz poprawka
`2bb13a4f8a848b0092e505abb967ee02a1a19e0d` z 14 grudnia 2026 r.
Te zasady są kontraktami projektowymi, a nie deklaracją, że wszystkie
wymienione funkcje już działają. Przy każdym zadaniu sprawdź stan aktualnego
commita. Zasady uzupełniają `.github/copilot-instructions.md`, istniejący
skill `mtk-pd10-development`, jego mapę walidacji i instrukcje użytkownika.

## 1. Przed edycją: baza, zakres, kontrakty

- Ustal `git status --short`, branch, HEAD, base PR i merge-base. Odczytaj
  `git diff` i `git diff --cached` dla lokalnych zmian oraz pełny diff PR
  względem base. Nie zastępuj nieznanych plików wersją z pamięci.
- Zidentyfikuj poprzednie działające zachowanie, powiązane usługi, procesy,
  formaty konfiguracji, API, sterowniki, stage0/init, DTS, Kconfig, pakowanie,
  build/cache i testy. Sprawdź wpływ na Recovery, eMMC i Termux.
- Zrealizuj kompletną zmianę w uzgodnionym zakresie. Nie usuwaj istniejącej
  funkcji tylko po to, aby uprościć UI; jeśli zmiana kontraktu jest zamierzona,
  wyjaśnij migrację i zapewnij testy zachowania, także negatywne.
- Nie mieszaj niezależnych refaktorów ani zmian sprzętowych bez powodu.
  Nie maskuj blokady przez `auto`, stub, mock, pustą funkcję ani raport PASS.
  Przy niedostępnych danych ukończ możliwą część i nazwij blokadę wprost.

## 2. Kontrakty, których nie wolno łamać

| Obszar | Wymagany kontrakt |
| --- | --- |
| Budzik | Lokalny alarm ma działać bez Wi-Fi, Internetu, SD i zewnętrznego głośnika, przy sprawnym PCM i wiarygodnym zegarze. Brak PCM/czasu raportuj jawnie; nie uznawaj cichego alarmu za sukces. |
| Współbieżność | Oddziel operacje Spotify, OAuth, DNS/TLS i Cast od harmonogramu budzika. Ogranicz również czas odczytu i obsługi HTTP; pojedynczy klient nie może zagłodzić pętli alarmu. |
| Procesy | Jawny właściciel zasobu, ograniczona liczba zadań, deadline monotoniczny, anulowanie, zamykanie deskryptorów, `waitpid`/reap i kontrola potomków. Stary worker nie może nadpisać nowszej konfiguracji ani odtworzyć usuniętego sekretu. |
| PCM | Wszystkie lokalne ścieżki korzystają ze wspólnej blokady/właściciela. Alarm ma pierwszeństwo nad MP3 i TEST SOUND; obsłuż EBUSY, retry, STOP, drzemkę i restart. Nie pozostawiaj blokady ani markera priorytetu po wyjściu. |
| Audio sprzętowe | Nie zgaduj wartości AFE/ABB/DL1/DMA/MT6329. Prześledź zweryfikowany profil i flagi od buildera do modułu i initramfs. Test hosta i rejestracja ALSA nie potwierdzają dźwięku. |
| Cast | Potwierdzenie komendy LOAD/PLAY lub widoczność odbiornika nie potwierdza słyszalnego alarmu; nie wyciszaj z tego powodu lokalnego alarmu. |
| Wi-Fi | Zapis tylko przy potwierdzonym trwałym eMMC rw. Niepoprawny profil, uprawnienia, symlink, błąd zapisu lub startu supplicanta nie mogą niszczyć działającego profilu ani uniemożliwiać nowego połączenia w RAM. |
| Sekrety | Hasła WPA, PIN, prywatny ICS i OAuth code/verifier/access/refresh token nie trafiają do logów, artefaktów ani repo. Tokeny i profile mają bezpieczne uprawnienia, atomowy zapis i kontrolę trwałości; nie nazywaj pliku 0600 szyfrowanym. |
| Spotify | Google Cast discovery ≠ Spotify Connect. Sprawdź aktualne oficjalne API, OAuth PKCE, redirect, uprawnienia, Premium, dostępność konta/aplikacji i ograniczenia API. Nie obiecuj uruchomienia nieaktywnego odbiornika bez dowodu. |
| Kalendarz/pogoda | Przy zmianie ICS/lokalizacji anuluj lub unieważnij wcześniejsze zadanie. Brak Wi-Fi, dane stale i błędy synchronizacji mają jawny status. Stary cache nie może pojawić się ponownie po usunięciu. |
| UI | Zawijanie UTF-8, granice paneli, zgodność obszarów dotyku z rendererem, tryby noc/dzień, zdjęcia, Wi-Fi i lokalne sterowanie nie ulegają regresji. |
| SD/USB/eMMC | Zachowaj jednego właściciela SD, bezpieczne odmontowanie, granice zapisu, identyfikację SYSTEM, EXT_CSD, readback i oryginalnego Androida. Nie flashuj automatycznie. |
| Wersja | Sprawdź `current/payload/runtime-version`, init, UI, raport i zawartość obrazu. Nazwa bazowego artefaktu może być starsza, ale nie może fałszować rzeczywistej wersji runtime. |

## 3. Testy regresji — scenariusze obowiązkowe dla dotkniętych kontraktów

- Wi-Fi: prawidłowy zapis, ponowne połączenie po restarcie, zmiana hasła,
  uszkodzony plik, brak zapisu eMMC, odrzucony symlink, awaria parsera lub
  wpa_supplicant; poprawny fallback RAM i brak sekretów w diagnostyce.
  Testuj parser/writer z faktycznej konfiguracji WPA, nie tylko mock.
- Budzik: odłączona sieć, brak SD, brak NTP przy wiarygodnym RTC/manualnym
  czasie, powolny/zawieszony Spotify i HTTP, zajęty PCM podczas MP3/test-tone,
  błąd PCM, Cast timeout/ACK, STOP, drzemka, ponowne uruchomienie, zmiana czasu
  i ponowna próba. Zegar niezweryfikowany jest stanem awarii, nie PASS.
- Spotify: jednorazowe state/verifier, błędny/replay callback, 401, 403, 429,
  timeout, refresh token, wylogowanie podczas pracy workera, brak aktywnej
  sesji, odrzucanie niepoprawnego inputu i brak sekretów w statusie/eksporcie.
  Testuj zgodność z bieżącym API; test mocka nie zastępuje testu konta.
- Multimedia/UI: poprawne i uszkodzone zdjęcia, UTF-8/długie napisy,
  zdjęcia w tle i fullscreen, tryby DAY/NIGHT/AUTO, pauza/next, dekoder,
  konkurencja alarm/PCM, przekazanie SD do USB. Nie kasuj dotychczasowych
  testów w celu dopasowania ich do regresji.
- Budowanie: testy negatywne, brak zależności, poprawność cache i flag,
  rzeczywista zawartość initramfs, zgodność ARM i rozmiar Recovery.

## 4. CI i bramki publikacji

1. Odtwórz pierwotny problem, a następnie uruchom test regresji na kodzie
   produkcyjnym. Nie zastępuj testu zachowania sprawdzeniem samego tekstu
   źródła, mockiem sukcesu ani samą kompilacją.
2. Sprawdź mapę walidacji i istniejące polecenia w `.github/workflows/`.
   Filtry `paths` dla PR muszą obejmować zmieniony kod i zależności,
   m.in. `home/`, `media/`, `nanonet/`, sieć, init oraz builder.
3. Dla zmian runtime wymagaj adekwatnych testów GCC i Clang, produkcyjnych
   testów hosta, QEMU/qtest oraz kompilacji ARM eMMC i Recovery. Dla zmian
   wspólnych uruchom obie ścieżki obrazów. Sprawdź realny plik Recovery:
   maksymalnie **6 291 456 bajtów**. Zachowaj weryfikację integralności.
4. Wykonaj wszystkie niezależne testy nawet przy wcześniejszym FAIL;
   agreguj błędy, zachowaj logi i zwróć niezerowy status, gdy wymagany test
   nie przejdzie. Zależne etapy mogą być SKIP, ale nie wolno liczyć ich jako PASS.
5. Zweryfikuj zakończone check-runs dla aktualnego HEAD i, jeśli CI buduje
   merge commit, jego powiązania z HEAD i base. Stary zielony run, queued,
   in_progress, cancelled, skipped albo brak wymaganego runu nie jest PASS.
   W raporcie podaj run URL/ID, badany SHA oraz pierwszy konkretny błąd.
6. Nie usuwaj testów, nie osłabiaj asercji, nie dodawaj `|| true`,
   `continue-on-error` ani filtrowania błędów na wymaganych bramkach.
   Jeżeli zmienia się kontrakt, uzasadnij to i zachowaj pokrycie awarii.
7. Zmiany tylko dokumentacji sprawdź przez składnię, linki, ścieżki,
   spójność i diff. Nie wymagaj pełnej kompilacji firmware bez powodu.
8. Status READY jest dozwolony dopiero po przejściu wymaganych bramek.
   Przy braku sprzętu oznacz wynik jako gotowy do testu, nie zweryfikowany
   sprzętowo. Nie merguj samodzielnie ani nie nadpisuj nowszej gałęzi.

## 5. Samodzielny CR przed każdym commitem / rekomendacją merge

Ponownie przeczytaj cały diff PR i swój diff. Prześledź wywołania między
plikami, stan po restarcie, procesy potomne, uprawnienia, walidację danych,
I/O i kontrakty testowe. Sprawdź nowe i usunięte pliki, regresje funkcji,
rozmiar obrazu, wpływ na MT6575 i zgodność Termux/Linux/BusyBox.

Dla każdej uwagi podaj priorytet (P0/P1/P2/P3), `plik:linia`, rzeczywisty
scenariusz, skutek, konkretną poprawkę i test zapobiegający powrotowi błędu.
Oddziel defekty od braków funkcjonalnych i niepotwierdzonych hipotez.
Zablokuj rekomendację merge przy nierozwiązanym P0/P1 lub czerwonej/brakującej
wymaganej bramce. Nie zgłaszaj jako błędu wcześniej uzgodnionego ograniczenia
bez sprawdzenia aktualnego zakresu. Nie wymyślaj wyników ani logów.

## 6. Format raportu końcowego

- STATUS: READY / NOT READY / BLOCKED; dokładny commit, branch i base PR.
- Co faktycznie zmieniono; ścieżki, przyczyna, zachowane kontrakty.
- Testy: polecenie, środowisko, PASS/FAIL/SKIP/NOT RUN, SHA, log i run URL.
- Build: ARM eMMC i Recovery, liczba bajtów, limit, identyfikator artefaktu.
- Dowody sprzętowe oddzielnie: tylko to, co potwierdzono na danym PD10.
- Znane braki, ryzyka, konkretne blokady i sposób następnej weryfikacji.

Nigdy nie raportuj jako „działa” głośnika, Wi-Fi po restarcie, Spotify,
Chromecasta, RTC ani innych funkcji sprzętowych tylko dlatego, że test hosta,
mock, QEMU lub kompilacja przeszły. Nie wymagaj ponownie danych, które są
już dostępne w repo lub w przekazanych logach.
