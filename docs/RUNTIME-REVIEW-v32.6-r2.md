# PD10 v32.6-r2 — SD po CMD12, nadzór WLAN i dowody z tabletu

Data analizy: 2026-12-13. Źródła porównane z `rocky57/Mtk` na commicie
`3314cc8d8517df719e685d58c64c32f89d1c3a9d`. Laboratorium: `pd10-qemu-r5-sd-stop`.

## Wynik

W fizycznym logu znaleziono konkretną przyczynę przejścia karty SD w wolny
tryb. Całe 4096 bajtów odczytu dotarło poprawnie, ale sterownik uznał
`OUT_OF_RANGE` w kończącym CMD12 za awarię. Uruchomił wtedy trwały fallback:
9,85 MHz → 985 kHz oraz odczyt wieloblokowy → pojedyncze bloki. Poprawka
zmienia kwalifikację tej odpowiedzi w ściśle określonym kontekście.

Wi-Fi dochodzi do WMT READY i zarejestrowania `wlan0`. Usługa użytkowa
ponawia start, ale dotychczas kasowała przyczynę wyjścia `wpa_supplicant`.
Naprawiono rejestrowanie przyczyny oraz osobny błąd obsługi DHCP: chwilowy
brak odpowiedzi kontrolnej nie może usuwać działającej dzierżawy.
Nie ma jeszcze fizycznego dowodu skanowania, asocjacji, WPA ani uzyskania IP.

## Materiał i ograniczenia

Przejrzano cały `PD10-USB-20261213-215233.log`: 5589 linii, 448134 bajty,
SHA-256:

```text
d8d03b2841d8015f41f45d075ad522b779efe8a8d490d3265c91e9aad4c01c81
```

To jedno uruchomienie tabletu, 12 pełnych i 22 krótkie raporty USB.
46 wystąpień BOOT_ID odnosi się do tego samego startu. Migawka sterowników
z 20,35 s jest odtwarzana 34 razy; wcześniejszy raport z 8,85 s pojawia się
12 razy. Wpis `ABSENT` w tym wcześniejszym raporcie nie oznacza późniejszego
usunięcia modułu. Powtarzany zapis pierwszej awarii SD nie jest nową awarią
za każdym razem. Tak samo wielokrotny zapis WMT ACK nie oznacza kolejnego
ładowania patcha przy każdym raporcie.

Znacznik `RUNTIME_REVISION=v32.6-r1` był zapisany w źródłach także po r4a;
sam nie identyfikuje dokładnego commita wgranego obrazu. Analizę logu
zestawiono z odczytanymi źródłami `3314cc8d`. Nowa paczka podnosi znacznik
do `v32.6-r2`; obraz należy wybierać według commita w Actions.

Nie dołączamy surowego logu użytkownika do publicznego repozytorium.

## 1. Karta SD — przyczyna i poprawka

Pierwszy pełny raport ma:

```text
CLOCK=9850000 WIDTH=4 READ_MULTI=1
SD_FIRST_FAILURE=none
```

Zachowany pierwszy błąd, uptime 42,108 s:

```text
phase=stop-status err=-5
cmd=18 arg=00e6bff0 failed_cmd=12 failed_arg=00000000
write=0 internal=0 blocks=8 blksz=512 bytes=4096 clock=9850000
cmd_err=0 data_err=0 stop_err=-5
cmd_resp=00000900 stop_resp=80000b00
```

Kolejne raporty pokazują `CLOCK=985000 WIDTH=4 READ_MULTI=0`. Błąd nastąpił
około 1,53 s po zgłoszeniu eksportu SD RW do komputera. To odczyt (`write=0`),
więc ten rekord nie dowodzi błędu zapisu. Nie ma też dowodu równoczesnego
montowania karty lokalnie i przez PC. Informacja o eksporcie nie dowodzi,
że komputer poprawnie zamontował system plików.

Wszystkie oczekiwane bajty dotarły przed STOP, pierwotna komenda i dane
nie mają błędu, a wskazanym błędem R1 jest bit `OUT_OF_RANGE`. Późniejsze
zerowanie `bytes_xfered` i obniżenie zegara są skutkiem klasyfikacji CMD12.
Zaokrąglona pojemność 7,21 GiB oraz adres odczytu wskazują okolicę końca
nośnika, ale dokładna liczba sektorów SD nie została zapisana. Nie ustalamy
z tego logu dokładnego końcowego LBA ani fizycznej przyczyny wystawienia bitu.

Linux 5.19 dokumentuje dopuszczalny `OUT_OF_RANGE` po otwartym CMD18,
bez wcześniejszego CMD23, i odpowiednio ocenia odpowiedź STOP. Odwołuje się
do rozdziału 4.3.3 specyfikacji SD. Nasz host ustawiał wcześniej
`stop.error=-EIO`, zanim warstwa blokowa mogła zastosować ten wyjątek.

Źródła:

- [Przypięty kernel, `mmc_blk_eval_resp_error` i `mmc_blk_stop_err_bits`](https://github.com/arzam16/linux-mt6577/blob/9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce/drivers/mmc/core/block.c).
- [Ta sama polityka w oficjalnym Linux 5.19](https://github.com/torvalds/linux/blob/v5.19/drivers/mmc/core/block.c).
- [Produkcyjny host SD](../current/payload/module/pd10-msdc-pio.c).

### Zakres warunku

Nowa funkcja `pd10_stop_error_bits()` usuwa wyłącznie `R1_OUT_OF_RANGE`
z oceny błędu, gdy STOP należy do aktualnego żądania, jest CMD12 z argumentem
zero, komendą danych było CMD18, nie ma SBC/CMD23, kierunek to odczyt,
komenda i dane nie zgłosiły błędu, a całe 2–16 bloków po 512 B odebrano.

Ta sama reguła obowiązuje przy zapisie pierwszego błędu i końcowej ocenie
żądania. Surowa odpowiedź karty pozostaje niezmieniona. Inne bity błędu R1,
błąd zakresu w początkowym CMD18, krótki transfer, CRC, timeout, zapis,
ograniczony CMD23 transfer oraz niedokończone busy nadal powodują błąd.
Nie podnosimy limitu zegara i nie zwiększamy bufora.

Dopiero po sukcesie całego żądania, wraz z zakończeniem busy, rośnie licznik:

```text
SD_STOP_OOR_IGNORED count=1 last_resp=80000b00
```

Nie jest to licznik wszystkich CMD18. Pozostanie zerowy, jeśli karta nie
zwróci opisywanej odpowiedzi. Jest publikowany w istniejącym `sd_status`.

### Odtworzenie na faktycznych funkcjach C

Test kompiluje produkcyjne `exec_cmd()` i `pd10_work()` z kontrolowanym MMIO.
Ten sam scenariusz wykonano na źródłach bazowych i poprawionych:

| Wynik | Baza r4a | Poprawka r2 |
|---|---:|---:|
| `stop_err` | -5 | 0 |
| Surowa odpowiedź STOP | `80000b00` | `80000b00` |
| Bajty oddane po zakończeniu żądania | 0 | 4096 |
| Resety po tym żądaniu | 1 | 0 |
| Uruchomienia fallbacku | 1 | 0 |
| Zegar w stanie hosta | 985000 | 9850000 |
| `READ_MULTI` | 0 | 1 |
| Pierwszy zapisany błąd | `stop-status` | `none` |
| Licznik dopuszczonego STOP | 0 | 1 |

To test hostowy prawdziwych funkcji sterownika. Nie jest pomiarem transferu
na fizycznym tablecie. Zachowanie zegara usuwa wykazaną przyczynę degradacji,
lecz nie gwarantuje dziesięciokrotnie większej przepustowości plików.

## 2. Wi-Fi — potwierdzony postęp i pozostały brak

W logu WMT identyfikuje MT6620 (`hw=8a11`, `rom=8a10`), akceptuje patch
`mt6620_patch_e3_hdr.bin` w 43 fragmentach, 42928 B, po czym zgłasza gotowość.
Pojawia się natywne `wlan0`, a zapis stanu modułu ma wartość `live`.

Kod `wlanProbe` wymaga sukcesu `wlanAdapterStart` przed rejestracją interfejsu.
Obecność `wlan0` jest więc dowodem przejścia dalej niż wcześniejsza awaria TX
podczas uruchamiania. Wniosek o osiągnięciu tej bramki wynika z kolejności
wykonania kodu, nie z oddzielnego kompletnego zapisu wszystkich ACK firmware.

Widać 202 różne rekordy `CMD53 OK`, wszystkie z `RESP=00001000`, i 240 par
PIO write begin/done. Samo `00001000` nie jest dowodem błędu SDIO. W logowaniu
komend odczyty są celowo ograniczane; brak zapisu każdej komendy RX nie
uprawnia do wniosku, że odbioru nie było.

Usługa użytkowa jest w stanie „starting” w 12 próbkach i „stopped” w 22.
Stary skrypt przekierowywał stdout/stderr supplicanta do `/dev/null`, więc
brakuje jego komunikatu oraz statusu wyjścia. Nie da się rzetelnie ustalić,
czy chodzi o inicjalizację nl80211, kontrolne gniazdo, ioctl, możliwości
sterownika czy inny błąd, jedynie na podstawie tych napisów.

### Wprowadzone zmiany usługi

- Dokładny status wyjścia, numer próby, backend, gotowość interfejsu
  kontrolnego i poprawnie rozpoznane stany WPA trafiają do diagnostyki.
- Pierwsza awaria pozostaje zachowana, oddzielnie od bieżącej i poprzedniej
  próby. Dane supplicanta przechodzą przez prywatny FIFO i filtr; surowy
  strumień nie jest zapisywany. SSID, hasła, PSK, diagnostyka kluczy i
  nieznane linie są pomijane, MAC i wartości w cudzysłowach maskowane.
- Dziennik ma maksymalnie 128 wpisów, a próba supplicanta maksymalnie 128
  sanitowanych komunikatów po 512 znaków, metadane i znacznik ograniczenia.
- Gotowość kontrolna ma limit 30 s. Po kolejnych awariach obowiązują przerwy
  5, 10, 20, 40 s; piąta kończy automatyczne próby z jednoznacznym statusem.
- Przejściowo pusta odpowiedź `wpa_cli status` nie kończy działającego DHCP.
  Dzierżawa jest usuwana przy potwierdzonym rozłączeniu albo zakończeniu
  procesu/interfejsu. Regresja sprawdza `COMPLETED → brak odpowiedzi →
  COMPLETED → DISCONNECTED` z jednym procesem DHCP do rzeczywistego rozłączenia.
- Worker ma własny plik tymczasowy statusu, oddzielny od hooka DHCP,
  oraz sprząta swoje procesy potomne i FIFO.

Raport USB eksportuje `wlan-status.txt`, `wlan-events.txt`,
`wlan-first-failure.txt`, `wlan-supplicant.txt`,
`wlan-supplicant.previous.txt` i `wlan-worker.txt`.

### Nierozstrzygnięta niespójność cfg80211

Port usuwa callback `set_default_key`, pozostawiając `add_key` i `del_key`.
Linux 5.19 w `wiphy_new_nm` ostrzega o takim zestawie operacji. Jest to
zgodne ze wzrostem taint o bit ostrzeżenia między zapisanymi migawkami,
lecz brak samego stosu WARN nie pozwala przypisać konkretnego ostrzeżenia.
[Warunek w oficjalnym kernelu](https://github.com/torvalds/linux/blob/v5.19/net/wireless/core.c).

Nie zmieniono tej ścieżki na pozorne powodzenie. Funkcja vendorowa nie ma
gotowej implementacji operacji wyboru klucza. Dopisanie callbacka zwracającego
sukces ukryłoby brak. Nowy zapis pełnego dmesg przy inicjalizacji radia
pozwoli odzyskać właściwy stos i dalszą przyczynę wyjścia usługi.

## 3. eMMC i pozostałe bloki

| Blok | Dowód z obecnego uruchomienia | Granica wniosku |
|---|---|---|
| eMMC | Prawidłowa geometria: 7634944 sektory USER, BOOT po 1 MiB, RPMB 128 KiB; generation=1; odczyt 512 B; blok RO | Nie pokazano błędu eMMC ani testu zapisu lub dużego transferu |
| USB | Composite CDC + mass storage, stan configured, high-speed | Eksport LUN nie potwierdza poprawności montowania na komputerze |
| Dotyk | Test pięciopunktowej kalibracji zaliczony | Nie zastępuje testu wszystkich gestów |
| G2D | Kopiowanie i blend potwierdzone odczytem wyniku | To akceleracja 2D |
| SGX / 3D | Brak modułu/interfejsu SGX i bibliotek EGL/GLES | Akceleracja 3D niedostępna |
| Bluetooth | WMT uruchomiony z Bluetooth disabled, brak HCI | Ta sesja nie testuje BT |
| Audio | Dekodowanie MP3 i ruch DMA widoczne | Brak potwierdzenia słyszalnego dźwięku; tor analogowy nie skonfigurowany |
| Bateria | MV=-1, PERCENT=-1, PRESENT=0 | Brak telemetrii; nie wolno wnioskować, że bateria ma 0% |

Nie zmieniono polityki eMMC. Pokazany przebieg nie uzasadnia strojenia jego
zegara. Podobny ogólny warunek STOP istnieje w dodatkowym hoście, ale jego
aktualny domyślny limit pojedynczego bloku nie wykonuje wykazanego CMD18/CMD12.
Osobny port multi eMMC wymaga własnego scenariusza i walidacji.

## 4. QEMU — domknięcie wykrytej luki

Dotychczasowe zaliczenie odczytu w gościu mogło nastąpić po fallbacku na
pojedyncze bloki. Model kończył odczyt na zadanej długości i sam nie odtwarzał
końcowego statusu otwartego strumienia karty.

Profil `sd-stop-range` emituje raz `0x80000b00` na CMD12 po w pełni odebranym,
prawidłowym CMD18 SD. Zwykłe busy kończy się normalnie. Profil nie dotyczy
eMMC, SDIO, niepełnych odczytów, błędów backendu ani nieprawidłowego zakresu.
Reset hosta i CMD0 nie uzbrajają go ponownie. Nie jest emulacją fizycznej
pojemności, elektrycznego timingu czy radia.

Dodano test rzeczywistego modelu C, 18. scenariusz qtest storage/SoC i
czwarty niezależny start ARM przez `run-linux.py --sd-stop-range`.
Gość wymaga poprawnych bajtów, dodatniego licznika dopuszczonego STOP,
`last_resp=80000b00`, `SD_FIRST_FAILURE=none`, `READ_MULTI=1` i identycznego
zegara przed/po powyżej 1 MHz. Sama deklaracja PASS nie wystarcza.
Nieaktywny profil, błąd, dodatkowy bit R1, niższy zegar lub brak kontroli
bajtów odrzucają wynik. Jeśli profil wykona się przy odczycie tablicy
partycji przed PID1, licznik sukcesu nadal dokumentuje tę ścieżkę sterownika.

Workflow zachowuje cache kompilatora; zmiana modelu i rewizji unieważnia
tylko zależny cache QEMU. Publikacja laboratorium wymaga wszystkich czterech
startów: normalnego, STOP-range, ownership-timeout i fw-no-ready.
Zwykły build Recovery i build eMMC nadal są oddzielnymi workflow.

## 5. Co rzeczywiście sprawdzono

- Faktyczne funkcje produkcyjnego hosta SD, w tym 22 scenariusze żądań,
  kontrole kontekstu wyjątku i pozostałych bitów R1: PASS.
- Stary i nowy kod na tej samej kompletnej odpowiedzi STOP: zachowanie
  przedstawione w tabeli odtworzone przed/po.
- Usługa WLAN: 11 testów procesu, FIFO, sanitacji, timeoutu i DHCP: PASS.
  Znaleziono i naprawiono wyścig samego testu między publikacją zdarzenia
  i statusu; pięć pełnych powtórzeń po poprawce również przeszło.
- Retencja pełnej awarii, nowa migawka inicjalizacji i świeży stan w CDC:
  PASS na rzeczywistych komendach raportujących z kontrolowanymi plikami.
- Faktyczny model MSDC: 10 grup; SDIO: 4; MT6620: 15; funkcje producenta:
  16; scenariusze Wi-Fi przez adapter: 13. PASS, także z ASan i UBSan.
- Runner gościa: 52 przypadki, 9 testów emitera C oraz rzeczywisty parser
  i kontrola stanu SD: PASS. Klient SDIO C: 9 grup PASS.
- Walidacja źródeł, składnia C i shell, diagnostyka sterowników oraz
  `tools/test-ci.py`: PASS. Test Recovery korzysta z kontrolnego obrazu
  fixture, nie jest nową kompilacją docelowego obrazu ARM.

Lokalnie użyto GCC 14.2. Pełnego nowego QEMU i kompilatora ARM tu nie było.
Procesowe fixture AF_UNIX pozostają wymagane w Actions, lecz lokalne
środowisko blokuje tworzenie tych gniazd. LeakSanitizer jest niezgodny z
tracerem środowiska; ASan i UBSan przeszły z wyłączonym wykrywaniem wycieków.
W Actions pozostają standardowe ustawienia sanitizerów i testy Clang.

Poprzedni [Actions QEMU #5](https://github.com/rocky57/Mtk/actions/runs/48753843488)
dla `3314cc8d` przeszedł kompilację QEMU, 17 testów storage/SoC, 13 scenariuszy
Wi-Fi, build ARM i trzy starty jądra. To potwierdzony wynik bazy, nie nowej
poprawki. Weryfikacja nowego qtest, czwartego startu i obrazów produkcyjnych
nastąpi dopiero po pushu w nowym Actions.

## 6. Wgranie źródeł do GitHuba i dalszy pomiar

Samodzielny skrypt `Update-Mtk-v32.6-r2-Termux.sh` pobiera `main` do osobnego
katalogu, sprawdza bazowe sumy plików, stosuje całą poprawkę, uruchamia testy,
tworzy commit i wykonuje zwykły push do `rocky57/Mtk`. Nie wymaga ZIP-a ze
źródłami. Obcych zmian nie nadpisuje, nie używa force-push i nie flashuje
tabletu. Tryb `--apply-only KATALOG` służy wyłącznie do lokalnego zastosowania
poprawki; `--resume KATALOG` do wznowienia przygotowanego checkoutu.

Po pushu wybierz nowy artefakt **PD10-Recovery-current-…** z workflow
**PD10 Recovery (one IMG)**, sprawdzając zgodność commita. Przy ocenie
regresji sprawdź też nowy **PD10 QEMU laboratory**. Artefakt Recovery ma
zawierać jeden plik IMG; w tym zadaniu obraz nie został lokalnie zbudowany.

W następnym fizycznym logu oczekiwany jest `RUNTIME_REVISION=v32.6-r2`.
Po operacji, która wcześniej powodowała spowolnienie SD, porównujemy
`CLOCK`, `READ_MULTI`, `SD_FIRST_FAILURE` i `SD_STOP_OOR_IGNORED`.
Gdy odpowiedź STOP się powtórzy, licznik powinien wzrosnąć przy braku
fallbacku. Brak tego statusu i licznik zero nie są samodzielnie awarią.

Dla Wi-Fi potrzebny jest stan po rzeczywistym połączeniu z punktem
dostępowym lub zachowany `wlan-first-failure.txt` wraz z nową migawką
radia. Żaden wynik syntetycznej maszyny QEMU nie nadaje fizycznemu Wi-Fi
procentowego prawdopodobieństwa działania.
