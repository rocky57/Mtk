# PD10 v32.6-r1 — awaria Wi‑Fi, stan pamięci i wyniki sprzętowe

Data: 2026-12-11. Materiał: `PD10-USB-20261211-070133.log`, 1812 wierszy,
SHA-256 `2d5a96de71b628169a0a7711b8c5c7bd65fb7e4da0fd857a2b3c35a3de3a433a`.
Numery wierszy odnoszą się do oryginalnego pliku użytkownika. Surowego logu
nie dołączamy do publicznego repozytorium.

**Potwierdzono błąd portu WLAN:** bufor TX jest zaalokowany, ale jego
wskaźnik w kontrolerze TX pozostaje NULL przy wyłączonej agregacji SDIO.
Pierwsza komenda pobierania firmware kopiuje dane pod ten adres.
Poprawka usuwa warunkową inicjalizację wskaźnika i sprawdza parametry
komendy przed zapisem. Nie zmienia zegarów ani wielkości buforów.

**eMMC ponownie przechodzi inicjalizację i odczyt jednego sektora.**
Odczyt EXT_CSD rozstrzyga geometrię BOOT/RPMB i przesunięcie MBR.
**SD przechodzi montowanie lokalnego FAT RO, lecz po przekazaniu PC
przechodzi w tryb awaryjny.** Obecny eksport nie zachował pierwotnego
błędu SD; r1 zapisuje go przed resetem kontrolera.

## 1. Który obraz i ile uruchomień

Log identyfikuje uruchomiony obraz jako `PD10-v32.6-unified` (m.in. 54,
174). Cztery pełne eksporty i osiem krótkich eksportów CDC powtarzają
te same zdarzenia. Identyczny PID 801 i czas około 15,42 s dotyczą jednego
wyjątku WLAN. Nie są czterema awariami ani czterema testami stabilności.

Wersja bazowa po naprawie BusyBox była zbudowana na GitHub:

- [eMMC, run 48720762935](https://github.com/rocky57/Mtk/actions/runs/48720762935)
- [Recovery, run 48720762861](https://github.com/rocky57/Mtk/actions/runs/48720762861)
- commit bazy: `c2aca42554f3632697e818c4b75398c2c66b8ff9`.

Te udane buildy dotyczą poprzedniego v32.6. Nie są wynikiem kompilacji
ani testem na tablecie poprawki r1.

## 2. Wi‑Fi: przyczyna i zakres naprawy

WMT rozpoznaje MT6620 `hw=8a11 rom=8a10`, przesyła 43 fragmenty patcha
i otrzymuje `WMT READY` (10–12). To postęp względem logu z 2026-12-10
23:18, który zatrzymywał się na `unsupported exact patch revision`.

W stosie nowego wyjątku występują `mmiocpy`, `nicTxInitCmd`,
`wlanImageSectionDownload`, `wlanAdapterStart` i `wlanProbe` (393–397).
Rejestr docelowy `r0=00000000`, a kod `e8a05378` zapisuje przez r0
(346–350, 416). Zachowana długość `0x818` to 2072 bajty: komenda
z nagłówkami oraz fragmentem firmware 2048 B.

W przypiętym sterowniku `nicTxInitialize()` przypisywał
`pucTxCoalescingBufPtr` tylko pod `#if CFG_SDIO_TX_AGG`.
Port ustawia tę opcję na 0, ale `nicTxInitCmd()` nadal bezwarunkowo
używa tego pola. `nicAllocateAdapterMemory()` wcześniej alokuje bufor.
Wadą jest pominięte przypisanie, nie brak większego bufora.

Zmiany w `current/payload/network/mt6620/port.py`:

1. Inicjalizacja wskaźnika także bez agregacji.
2. Sprawdzenie adaptera, komendy, klasy TC, źródła, celu i długości
   przed zmianą nagłówka i kopiowaniem.
3. Kontrola pojemności po wyrównaniu DWORD oraz zakresu pola HIF.
4. Zerowanie dopełnienia, aby do HIF nie trafiały stare końcowe bajty.

Test kompiluje rzeczywiste funkcje vendora z produkcyjną transformacją.
Stary kod przy agregacji 0 odtwarza próbę kopii pod NULL. Kod po poprawce
przechodzi oba ustawienia agregacji, komendę z logu, wszystkie 4085
poprawnych długości 8–4092 B i 15 przypadków niepoprawnego wejścia.

`mmiocpy` nie jest tutaj dowodem wadliwego kopiowania MMIO:
przypięty ARM kernel umieszcza `mmiocpy` i `memcpy` przy tym samym
wejściu do funkcji. Pełne uzasadnienie, pierwotne źródła i ograniczenia
testów: [CRASH-v32.6-r1.md](../current/payload/network/mt6620/CRASH-v32.6-r1.md).

Naprawa dotyczy konkretnego miejsca awarii. Nie potwierdza jeszcze
pobrania całego firmware na fizycznym SDIO, skanowania, WPA2, DHCP
ani ruchu sieciowego. Obsługa ACK i pozostałe ścieżki HIF nie zostały
przebudowane w tym hotfixie.

## 3. eMMC: co ustalono zamiast kolejnej zmiany taktowania

Nowe urządzenie `M4G1FB 3.64 GiB` jest zarejestrowane (317–320).
`EXT_CSD rev=5 partition_access=0 sectors=7634944` i `read PASS bytes=512`
potwierdzają rzeczywisty odczyt PIO (308, 320). Sysfs wskazuje RO=1
(333–334). Ten poziom działania był już osiągnięty w v30.16;
obecny pomiar potwierdza jego przywrócenie po awariach v31.2.

| Pole odczytane z urządzenia | Wartość |
| --- | ---: |
| Sektory surowego USER | 7634944 |
| Rozmiar jednej partycji BOOT | 1048576 B |
| Rozmiar RPMB | 131072 B |
| Mnożniki GP0–GP3 | wszystkie 0 |
| Wybrana partycja sprzętowa | USER, 0 |
| MBR w surowym USER | LBA 7936 |
| Generacja stanu | 1 |

Przesunięcie MBR jest teraz wyliczone z bieżącej geometrii:

```text
MBR raw LBA    = (0x600000 - 2*1048576 - 131072) / 512 = 7936
SYSTEM raw LBA = 7936 + 96032 = 103968
SYSTEM bytes   = 103968 * 512 = 0x032c4000
```

Ostatnie dwie wartości są wynikiem zastosowania istniejącej mapy płyty,
nie osobnym odczytem całego SYSTEM. Surowy USER i liniowy adres scattera
to różne przestrzenie; nie należy używać tego obliczenia jako instrukcji
flashowania. Nie ma jeszcze wyniku kontroli MBR/EBR/SquashFS przez stage0,
testu DMA, zapisu ani ponownej inicjalizacji po błędzie.

Widoczne `CMD6 arg=03af0101` (315) ustawia ulotny
`EXT_CSD[175] ERASE_GROUP_DEF=1`; nie jest kasowaniem ani zapisem sektora.
Domyślna blokada zapisu eMMC pozostaje aktywna. USB eksportuje kartę SD,
nie eMMC. Nowy hotfix nie zmienia polityki zapisu.

Tło i uzasadnienie mapowania: [STORAGE-AUDIT-v32.6.md](STORAGE-AUDIT-v32.6.md).

## 4. SD: widoczna sekwencja i brakujący dowód

| Czas od startu | Zdarzenie | Wiersz |
| ---: | --- | ---: |
| 6,01 s | Wykryte SDHC, następnie SB08G 7,21 GiB | 266–267 |
| 6,15 s | Pojedynczy odczyt CMD17 przy 9,85 MHz kwalifikuje próby CMD18 | 268 |
| 8,24 s | Lokalny FAT RO / MEDIA | 218 |
| 32,08 s | Początek przekazania karty komputerowi | 219 |
| 34,27 s | PC OWNER / RW | 220 |
| 36,00 s | Udany reset kontrolera, potem fallback | 421–422 |
| późniejszy status | 985000 Hz, jeden sektor, karta nadal obecna | 341 i powtórzenia |

Stary tekst o „16 blocks PIO qualified” przeceniał wykonany test:
algorytm porównywał pojedynczy sektor CMD17, a potem dopuszczał CMD18.
Nie był to potwierdzony odczyt 16 sektorów. Komunikat został poprawiony.

`recovery 0` jest wynikiem resetu, a nie pierwotnym errno.
Nie ma podstaw do wskazania konkretnego CRC, napięcia, bufora, karty,
USB czy CMD12 jako przyczyny tego zdarzenia. Zidentyfikowano natomiast
milczące ścieżki błędu stop/R1b, które mogły pozostawić taki niepełny zapis.

Sterownik r1 przechwytuje pierwszy incydent rzeczywistego żądania
blokowego **przed W1C i resetem**: fazę, CMD/ARG, błędną komendę,
osobne cmd/data/stop errno, odpowiedzi, INT/STS/PS/FIFO/CFG,
rozmiar transferu, przesłane bajty, uptime i zegar. Niezmienna kopia
pozostaje w `sd_status` jako `SD_FIRST_FAILURE`; eksport CDC już czyta
ten plik. Późniejsze skasowanie flag nie usuwa dowodu.

Przy `internal=1` `error`/`failed_cmd` opisują próbę kwalifikacji;
pozostałe błędy, rozmiar i liczba bajtów opisują pierwotne żądanie core.
Pierwszy incydent może być odzyskany, więc należy czytać jego fazę
wraz z końcowym wynikiem żądania. Testy wykonują rzeczywiste
`exec_cmd()`/`pd10_work()` z kontrolowanym MMIO, w tym 8192 B danych
CMD18 i następujące po nich różne awarie CMD12.

Nie zmieniono częstotliwości, rozmiaru buforów, limitu bloków ani
algorytmu transferów. Następny log ma rozstrzygnąć konkretną ścieżkę
błędu przed kolejną zmianą zachowania sterownika.

## 5. Bluetooth, grafika i pozostałe bloki

| Podsystem | Dowód w nowym logu | Granica wniosku |
| --- | --- | --- |
| G2D 2D | COPY/BLEND z kontrolą pikseli, 5,92 s (265) | Rzeczywisty test 2D, wykonany przed Oops |
| SGX531 / 3D | SGX module=0, device=0, render nodes=0, EGL/GLES=0 | Brak gotowego interfejsu 3D i testu renderowania; G2D nie zastępuje SGX |
| Bluetooth | HCI_DEVICES=0 | Brak potwierdzonego hci0; dotychczasowy snapshot nie mówi, czy wybrano HCI |
| Audio DMA | 40 poprawnych ruchów wskaźnika DMA i STOP, 8,90 s (331–332) | Cichy bufor; analogowy tor nie jest skonfigurowany |
| MP3 / ALSA | 64 KiB PCM 44,1 kHz stereo (16), ALSA playback=0 | Dekodowanie CPU; nie potwierdza słyszalnego dźwięku |
| GT827 | Pięć punktów CAL PASS (9) | Nie jest testem pełnego multitouch, gestów ani suspend |
| BMA250 | ID03, XYZ i FRESH111 (337) | Jest odczyt; macierz osi i obrót interfejsu nie zostały zweryfikowane |
| Kamery | OV2659/OV7675 timeout -110, brak aktywnych rails/MCLK (277, 290) | Nie potwierdza modelu ani braku fizycznych kamer; V4L2 nie jest gotowe |
| RTC | Stabilny licznik, raw year42 = 2010 | Interfejs istnieje, data jest niepoprawna |
| Bateria | 3492–3501 mV, estymata 3–4% | Procent z napięcia, bez potwierdzonego pomiaru prądu |
| Watchdog | BIND_watchdog=BOUND:mtk-wdt | Odziedziczony driver, nie domyślnie wyłączony watchdog |

Domyślne Actions mają `PD10_BT_ENABLE=0`. Ponieważ stary raport nie
zachowuje wybranej opcji, a odłączenie WMT po błędzie WLAN może usunąć HCI,
ten log nie rozstrzyga wyniku próby z włączonym Bluetooth. Nowe pole
`BT_HCI_REQUESTED` podaje żądanie z DT niezależnie od liczby HCI.

Opis watchdog w rejestrze poprawiono po sprawdzeniu przypiętego
[mtk_wdt.c](https://github.com/arzam16/linux-mt6577/blob/9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce/drivers/watchdog/mtk_wdt.c).
Ten fork obsługuje wariant MT6577 z właściwym kluczem MODE przesuniętym
o 8 bitów, restartem i podtrzymaniem watchdog uruchomionego przez bootloader.
Nie zmieniono DT na podstawie samego bindingu.

Pełny zakres implementacji i braków pozostaje opisany w
[rejestrze sterowników](DRIVER-STATUS-v32.6.md) oraz
[audycie GPU](GPU-AUDIT-v32.6.md). Hotfix nie dodaje działającego SGX,
analogowego audio, kamer ani usług parowania Bluetooth.

## 6. Raport błędu, który zachowuje początek wyjątku

Stary eksport używał `dmesg | tail -n 80`. Przez to log ma rejestry
i końcówkę stosu, ale nie ma pierwszego nagłówka Oops, pełnego PC ani
taint. `Process busybox` jest nazwą procesu wywołującego insmod;
nie oznacza powrotu wcześniejszego błędu wyboru BusyBox w CI.

Przy błędzie insmod lub braku WLAN po probe r1:

- zachowuje pełne dmesg i wynik ładowania modułu przed `radio_quiesce`;
- publikuje cały `radio-failure.txt` atomowo;
- odświeża status sterowników po awarii;
- eksportuje ten plik jako pierwszy szczegół pełnego raportu CDC;
- dodaje boot ID, uptime snapshotu, surowy taint i initstate WLAN.

Krótki i pełny eksport zawierają `RUNTIME_REVISION=v32.6-r1`.
Maska taint jest surową maską przyczyn; sama nie wskazuje winnego drivera.

## 7. Build, cache i wdrożenie

Zachowano oba Actions i nazwy obrazów v32.6. Po pushu na main budują się
eMMC i `PD10 Recovery (one IMG)`. Recovery w profilu `current` nadal
publikuje jeden IMG; profil `baseline` buduje stary obraz ratunkowy,
więc nie zawiera tej poprawki. Nazwa artefaktu zaczyna się od
`PD10-Recovery-current-`.

Cache pozostaje włączony. Hash przekształconego źródła WLAN wykrywa
zmianę `nic_tx.c`; nie należy ręcznie usuwać całej bazy ani toolchainów.
Nowy runtime trzeba zbudować, a nie pobrać ponownie stary udany artefakt.

Samodzielny `Fix-Mtk-v32.6-r1-Termux.sh` zawiera zmienione pliki.
Domyślnie klonuje publiczne `rocky57/Mtk/main` do osobnego katalogu,
sprawdza wszystkie pliki bazowe przed zapisem, nakłada zmianę,
uruchamia test pakowania, tworzy commit i wykonuje zwykły push.
Odmienne pliki bazowe powodują przerwanie przed modyfikacją.
Powtórne uruchomienie na tej samej poprawce jest idempotentne.
Tryb `--apply-only /ścieżka/do/Mtk` nie loguje się i nie wykonuje pusha.

## 8. Zakres weryfikacji

Przeprowadzono testy regresji rzeczywistych funkcji TX i MSDC, statusu,
zachowania pełnego raportu radia oraz istniejące testy integracji
WLAN i polityki pamięci. Wyniki przygotowania wydania:

- Publiczny repack i `bash <wrapper> --self-test`: PASS, kod wyjścia 0.
- `python3 tools/test-ci.py`: PASS; import, bootstrap, routing Actions,
  publiczne zasoby i pojedynczy Recovery na fixture. To nie rozmiar r1 IMG.
- `git diff --check`: PASS.
- Kconfig na hoście: SKIP, brak narzędzia `conf`; bramka `olddefconfig`
  podczas rzeczywistego builda ARM pozostaje obowiązkowa.
- Tworzenie rzeczywistych SquashFS/ext4 na hoście: SKIP, brak części
  narzędzi systemów plików. Fixture i kontrola geometrii przeszły;
  preflight z właściwymi narzędziami pozostaje wymagany w Actions.
- Wypisane `SKIP audio capture` pochodzą z celowo nieistniejących lub
  niepoprawnych fixture testu polityki profilu audio; nie są testem głośnika.

Testy hosta nie zastępują kompilacji ARM ani próby nowego obrazu
na urządzeniu. Rozmiar rzeczywistego r1 Recovery i zapas do 6 MiB
muszą zostać sprawdzone przez dotychczasową bramkę Actions.

Oczekiwane dowody z następnego startu:

1. `RUNTIME_REVISION=v32.6-r1`, jeden boot ID, świeży czas snapshotu.
2. Brak tego Oops; wynik przejścia przez pobieranie firmware i probe.
   Dopiero interfejs, skan, WPA2, IP i ruch potwierdzą Wi‑Fi użytkowe.
3. Przy kolejnym fallback SD kompletne `SD_FIRST_FAILURE`, z fazą
   i komendą sprzed resetu.
4. Dla testu Bluetooth wybrana opcja HCI i `BT_HCI_REQUESTED=1`,
   następnie rzeczywisty wynik HCI. Sam checkbox nie daje parowania.
