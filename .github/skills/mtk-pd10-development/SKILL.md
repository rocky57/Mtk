---
name: mtk-pd10-development
description: >-
  Rozwijaj, diagnozuj i weryfikuj repozytorium rocky57/Mtk dla tabletu
  PD10 MT6575 z Linux 5.19 i Nano Home. Używaj przy naprawach błędów
  Termux/Manjaro, sterownikach eMMC/SD/USB/MT6620/audio/GPU, aplikacjach
  HOME i LAN, portowaniu kodu MediaTek, analizie stock ROM/firmware,
  buildach ARM, QEMU, GitHub Actions oraz samodzielnych skryptach
  aktualizacji. Zachowuj istniejącą architekturę, dane urządzenia
  i ciągłość pracy.
---

# Rozwój Mtk / PD10

Doprowadź zleconą zmianę do działającej implementacji i sprawdzalnego wyniku.
Odpowiadaj po polsku. Wykorzystuj aktualne źródła i dostępne dowody;
historyczne notatki traktuj jako stan z opisanej daty.

## 1. Ustal punkt wyjścia

1. Odczytaj obowiązujące `AGENTS.md`, `.github/copilot-instructions.md`,
   `docs/Mtk-PD10-instrukcje-projektu(1).txt` i części `README.md`
   dotyczące zadania. Uwzględnij nowsze polecenia użytkownika.
2. W istniejącym checkoutcie sprawdź:
   `git status --short`, `git branch --show-current`, `git rev-parse HEAD`,
   `git diff --stat` oraz `git diff --cached --stat`.
   Upewnij się, że pracujesz w Mtk. Nie klonuj kolejnej kopii, jeżeli właściwy
   checkout jest dostępny. Nie wypisuj adresów z osadzonymi poświadczeniami.
3. Ustal, czy analizujesz wersję z repo, nieopublikowany patch,
   wygenerowany wrapper czy uruchomiony obraz. Odczytaj właściwe
   `RUNTIME_REVISION`, `current/snapshot.json` i nazwy wyjściowe w builderze.
   Nie zmieniaj numerów wersji mechanicznie.
4. Przeczytaj [mapę repozytorium](references/repository-map.md).
   Używaj `rg` i ograniczaj wyszukiwanie do odpowiednich katalogów.
   Czytaj dostępne logi; nie zakładaj dostępu do poprzednich rozmów ani sprzętu.
   O brakujące dane pytaj dopiero, gdy stanowią konkretną przeszkodę.
5. Jeśli podczas pracy pojawi się nowy commit, pull lub ponowne zastosowanie
   stash/patcha, porównaj cały przychodzący commit z lokalnymi zmianami:
   `git show`, `git diff`, `git diff --cached` i — przy konflikcie —
   `git ls-files -u`. Prześledź też wywołujące go ustawienia, testy i dokumentację;
   nie oceniaj zgodności tylko po wskazanym pliku. Nie nakładaj ponownie starego
   patcha przed sprawdzeniem, czy upstream już rozwiązał problem pełniej.
   Zachowaj wszystkie zatwierdzone zmiany upstream. Konflikty rozwiązuj
   punktowo, nie zostawiaj markerów. Nie nadpisuj niepowiązanych zmian lokalnych;
   gdy decyzja o ich scaleniu jest niejasna, zapytaj użytkownika.

Podaj krótko ustaloną rewizję, źródło problemu lub hipotezę oraz zakres zmiany.
Przy dłuższej pracy informuj o istotnych ustaleniach.

## 2. Dopasuj przebieg pracy

### Błąd testu lub aktualizacji w Termuxie

- Prześledź pełny łańcuch: updater → Python → natywny program C → operacja
  systemowa. Znajdź w źródle wywołanie odpowiadające pierwszemu błędowi.
- Sprawdź `TMPDIR`, `PREFIX`, interpreter, kompilator, ścieżki,
  uprawnienia, katalog roboczy i dziedziczone środowisko.
  Lokalny błąd `mkstemp`/otwarcia pliku nie dowodzi awarii eMMC tabletu.
- Odtwórz problem i dodaj użyteczną diagnostykę z `errno` oraz nazwą operacji.
  Nie usuwaj testu ani jego asercji dotyczących badanego zachowania.
- Popraw wszystkie aktywne miejsca z tą samą przyczyną w uzgodnionym zakresie,
  również helpery C. Samo ustawienie `TMPDIR` w shellu nie naprawi C,
  który używa literalnego `/tmp/...`.
- Uwzględnij ustawiony, pusty, brakujący i niedostępny katalog tymczasowy,
  spacje oraz zbyt długą ścieżkę, jeżeli dotyczy implementacji.
  Nie maskuj błędnej konfiguracji pozornym sukcesem.
- Zachowaj źródła po błędzie i możliwość wznowienia. Sprawdź ponowne
  uruchomienie patcha i wszystkie potrzebne pliki w commicie.
  Nie wpisuj do nowych skryptów nazwy losowego katalogu konkretnego użytkownika.

### Port sterownika, boot lub pamięć masowa

- Porównaj oryginalny kod MT6575 3.0.13, dostępne źródła MediaTek,
  ostatnią działającą implementację, logi PD10 i API docelowego kernela 5.19.
  Zweryfikuj przypięte rewizje w aktualnych skryptach.
- Gdy użytkownik dostarcza stock ROM, najpierw sprawdź jego spis (`7z l`)
  i rozróżnij pełne drzewo źródeł od skompilowanego firmware. ROM może nadal
  zawierać użyteczny kernel, ramdisk i system Android: zweryfikuj model,
  board, SoC, wersję kernela i build.prop, a następnie hashe każdego badanego
  wariantu. Nie wymagaj uruchamiania starego Androida, jeśli wystarczy analiza
  statyczna. Wypakowuj tylko potrzebne elementy; nie flashuj ani nie wykonuj
  binariów. Nie kopiuj zamkniętego firmware ani jego zdeasemblowanego kodu do
  repozytorium. Publiczna kopia na GitHubie nie oznacza licencji: sprawdź
  nagłówki i LICENSE. Gdy źródło jest oznaczone jako proprietary/confidential,
  nie portuj ani nie odtwarzaj jego kodu; ogranicz notatki do technicznych
  faktów i implementuj wyłącznie na podstawie niezależnie licencjonowanych
  źródeł lub publicznej specyfikacji.
- Dla Android sparse `system.img` użyj `simg2img` przed inspekcją ext4.
  Odczytuj pliki selektywnie przez `debugfs`; dla audio szukaj HAL-a
  (`libaudio.primary.*.so`), audio policy, ustawień/kodeka i sterownika
  kernela. `readelf`, `llvm-nm` i `llvm-objdump` pomagają ustalić symbole,
  granice i wywołania. Zgodność modelu nie wystarcza: jeśli hash kernela
  różni się od wcześniejszego stock evidence, traktuj go jako osobny wariant
  i porównaj funkcje/rejestry przed użyciem.
- Dla audio użyj binariów stock jako źródła do odtworzenia sekwencji routingu,
  zegarów i PMIC, gdy brakuje aktywnego zrzutu z urządzenia. Nie fabrykuj
  przechwyceń PCM ani nie osłabiaj walidatora profilu, by zaakceptował
  statycznie odgadnięte wartości. Osobno śledź ścieżkę analogowego głośnika,
  PCM/DL1, gain i wyłączenie wzmacniacza. Disassembly i test hostowy nie
  potwierdzają dźwięku: każda nowa ścieżka wymaga krótkiego, ograniczonego
  głośnością testu na fizycznym PD10 oraz weryfikacji zatrzymania/wyciszenia
  po błędzie.
- Prześledź flagi budowania od wrappera CI przez `rebuild.sh`, resolver
  profilu, `prepare.py` i kompilator aż do raportu oraz zawartości initramfs.
  Tryb `auto` ma jawnie rozwiązywać wyłącznie zweryfikowany profil; przy jego
  braku pozostać w trybie diagnostycznym. Nie uznawaj samej wartości zmiennej
  środowiskowej za dowód, że wariant faktycznie został zbudowany.
- Prześledź efektywną konfigurację runtime od stage0/init i cmdline przez
  parametry modułu, Device Tree i politykę kernela. Wartość domyślna w module
  może zostać nadpisana przez wywołujący ją skrypt.
- Przy Wi‑Fi prześledź cały tor: start `radio_worker` i WMT/STP, enumerację
  SDIO, `wlan_mt6620`, pojawienie się netdev, start `wifi-service.sh`,
  konfigurację backendu WPA, połączenie z HOME przez lokalny socket kontrolny
  i DHCP. Jeśli użytkownik potwierdzi działanie na urządzeniu, zapisz to jako
  obserwację sprzętową użytkownika, nie jako wynik logu ani dowód dla każdego
  obrazu; ustal wersję i czy sprawdzono zimny start/restart. Oddziel
  działanie po ręcznym połączeniu od automatycznego odtworzenia sieci.
  Sprawdź, gdzie trzymane są poświadczenia: przy `PD10_EMMC_STATE=rw` HOME
  zapisuje profil WPA root-only (0600) przez `SAVE_CONFIG` i synchronizuje
  plik; Recovery/RAM pozostaje tymczasowy. Plik nie jest szyfrowany. Nigdy
  nie zapisuj SSID/hasła do raportów, logów ani eksportu konfiguracji.
- Prześledź integrację: Kconfig/Makefile, DTS, clocks/reset/IRQ,
  DMA/cache/synchronizację, probe/remove, firmware, init i pakowanie modułu.
  Implementuj cały przepływ potrzebny do funkcji objętej zadaniem.
- Zachowaj tożsamość karty, aktualność EXT_CSD, walidację MBR/EBR,
  marker SYSTEM, UUID stanu, odczyt zwrotny i granice dozwolonych zapisów.
  Nie zastępuj wyliczonego mapowania listą zgadywanych offsetów.
- Utrzymuj jednego właściciela karty SD i poprawne przekazanie do USB.
  Nie wykonuj testów zapisu na fizycznym nośniku.
- Rozdziel funkcję zaimplementowaną od faktycznie potwierdzonej:
  rejestracja modułu, widoczne urządzenie, G2D, model QEMU czy stub
  nie dowodzą działania całego podsystemu na tablecie.
- Przy zmianach wydajności odczytu używaj istniejącego benchmarku urządzenia
  i logów czasu etapów startu. Oddziel zimny start/kopiowanie do cache od
  późniejszych odczytów; sama wyższa częstotliwość nie dowodzi przyspieszenia.
  Nie deklaruj poprawy sprzętowej bez porównywalnego pomiaru na PD10.

### Nano Home, multimedia lub panel LAN

- Sprawdź połączenie HOME → konfiguracja/status → proces/usługa → nośnik
  lub sieć. Zachowaj ograniczenia pamięci, czasu i wielkości danych.
- Zachowaj uwierzytelnianie, walidację wejścia, CSRF/Origin i ograniczenia
  do sieci lokalnej tam, gdzie obowiązują. Nie zapisuj sekretów w logach.
- Rozróżniaj tryb Recovery z ustawieniami w RAM od trwałego stanu eMMC.
  Nie deklaruj zapisu ustawień, zanim operacja zapisu się powiedzie.
- Sprawdzaj produkcyjne ścieżki odpowiednimi testami HTTP, dekodowania,
  własności SD lub odtwarzania; nie ograniczaj walidacji do szukania tekstu w pliku.

## 3. Wprowadź spójną zmianę

Edytuj aktywne źródła w `current/payload/`. Zmieniaj wrapper, narzędzia
i CI tylko wtedy, gdy wymagają tego integracja lub kontrakt aktualizacji.
Zachowuj archiwa porównawcze oraz niezwiązane zmiany użytkownika.

Stosuj istniejący builder, przypięte zależności, Podmana i cache przyrostowy.
Zmianę architektury lub sposobu instalacji uzgodnij, jeżeli bieżące zlecenie
jej nie autoryzuje. Rutynowe poprawki, odczyty i testy wykonuj samodzielnie.

W shellu cytuj ścieżki i dobieraj składnię do interpretera: Bash hosta oraz
BusyBox `sh` urządzenia mają różne możliwości. Nie zakładaj `sudo`
ani stałego prefiksu Termuxa. Twórz pliki tymczasowe bez kolizji,
sprawdzaj błędy I/O i sprzątaj wyłącznie własne pliki.

## 4. Zweryfikuj właściwy kontrakt

Przeczytaj [mapę walidacji](references/validation.md). Uruchom test odtwarzający
błąd, testy dotkniętego podsystemu i wymagane bramki integracji.
Dla logiki narażonej na regresję sprawdź także odrzucenie błędnego wejścia.
Wybieraj testy zachowania, nie testy kopiujące implementację.

Nie wyłączaj testów, integralności obrazu ani kontroli eMMC, żeby uzyskać PASS.
Gdy test wymaga zmiany po celowej zmianie kontraktu, wyjaśnij dlaczego i utrzymaj
kontrolę negatywnych przypadków. Nie traktuj SKIP jako PASS.

Dla samych instrukcji/promptów sprawdź frontmatter, linki, ścieżki, komendy
oraz spójność z repo. Nie buduj firmware bez potrzeby.
Gdy narzędzia są niedostępne, wykonaj pozostałe sensowne kontrole
i jasno opisz konkretną niewykonaną bramkę.

## 5. Przygotuj wynik

- Gdy zadanie obejmuje aktualizację, wygeneruj jeden samodzielny plik SH
  dla wskazanego hosta przez istniejący mechanizm. Standardowe uruchomienie
  ma pozostać `bash nazwa-skryptu.sh`, a resume ma być opcją ratunkową.
- Dla Manjaro odtwarzaj wrapper z edytowalnego payloadu przez `tools/repack.py`.
  Dla Termuxa utrzymaj właściwy istniejący updater i jego tryby; nie uruchamiaj
  na telefonie buildera kontenerowego bez potwierdzenia jego przeznaczenia.
- Ustal wymagany tryb obrazu. Recovery HOME i BOOTIMG+SYSTEM są osobnymi
  ścieżkami. Zachowaj limit Recovery, Androida i układ partycji.
  Flashowanie wykonuje użytkownik jako oddzielną czynność.
- Uaktualnij odpowiedni raport techniczny: rewizja, zmiana, dowody,
  pozostałe braki i jednoznaczny następny krok. Nie dopisuj deklaracji
  sprawnego sprzętu na podstawie samych testów hosta.
- Sprawdź diff i staging. Publikuj tylko w uzgodnionym zakresie.
  Bez ustalenia bezpośredniego pushu do `main` przygotuj branch/PR.
  Zachowaj lokalną pracę i nie nadpisuj nowszego zdalnego stanu.

W odpowiedzi końcowej podaj: **co zmieniono i dlaczego**, **zmienione pliki**,
**wykonane testy**, **niewykonane testy**, **dokładny commit/artefakt**
i **sposób uruchomienia lub weryfikacji**. Deklaruj ukończenie wyłącznie
w zakresie popartym implementacją i wynikami.
