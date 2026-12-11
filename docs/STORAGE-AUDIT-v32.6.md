# PD10: audyt eMMC, SD i wspólnego hosta SDIO — v32.6

Data audytu: 2026-12-11. Podstawa: wszystkie 11 dostępnych logów build/runtime,
zrzuty stock Androida, historia v30.14–v32.5 oraz źródła docelowego kernela.
Numery linii odnoszą się do oryginalnych plików użytkownika, przed filtrowaniem.
Surowe logi zawierają dane urządzenia i pozostają poza publicznym repozytorium.

## 1. Wynik

Samo zmniejszanie zegara i rozmiaru transferu nie mogło rozwiązać dwóch
konkretnych błędów logicznych:

1. **SYSTEM był szukany w niewłaściwej przestrzeni adresowej.** Stockowy dysk
   `mmcblk0`, adresy liniowe scatter i nowy surowy obszar USER eMMC mają różne
   początki. `96032` jest sektorem SYSTEM względem stockowego MBR; nie jest
   bezwzględnym sektorem USER. `0x034e4000` jest z kolei adresem liniowym scatter.
   Poprawne przesunięcie wymaga rzeczywistego EXT_CSD, a nie kolejnej stałej.
2. **Po błędzie I/O ponowna inicjalizacja eMMC traciła stan wymagany przez
   własną politykę komend.** CMD0 zerował `ext_seen`, Linux 5.19 przy `oldcard`
   pomija ponowny odczyt EXT_CSD, a następny CMD6 był odrzucany z `-EPERM`.
   Host nie potrafił wyjść z pierwszej awarii odczytu.

Osobny problem potwierdzony w najnowszym logu runtime to błędy CRC odpowiedzi
przy włączaniu szerszej magistrali oraz błędy danych CMD18/DMA. Ich przyczyna
elektryczna lub konfiguracyjna nie jest rozstrzygnięta przez te logi. Naprawa
adresowania nie usuwa błędów CRC. Zmiany v32.6 naprawiają mapowanie i recovery,
uzupełniają obsługę zakończenia komend i rejestrację błędów; nie są raportem
z udanego uruchomienia nowej wersji na tablecie.

## 2. Inwentarz wszystkich logów

W raportach `PD10-USB-*` ta sama zawartość `dmesg` bywa wypisana wielokrotnie.
Powtórzone zdarzenia o identycznym czasie kernela nie oznaczają kolejnych
niezależnych restartów lub kolejnych awarii. Daty plików służą identyfikacji;
RTC w tych uruchomieniach zgłaszał nieważny czas.

| Plik oryginalny | Linie | Najważniejszy wynik i miejsce |
| --- | ---: | --- |
| `PD10-USB-20261210-095712.log` | 4636 | v30.14: SD wykryte, FAT RO działa (36–51), test 64 KiB zakończony (380–381). Początkowe SDIO CMD52 timeout (22–27) nie uniemożliwiły enumeracji (52). |
| `PD10-USB-20261210-100641.log` | 1730 | v30.15: FAT i 64 KiB RO działają (449–460); test trwa od czasu 8.690792 do 18.438543 s (128, 630). |
| `PD10-USB-20261210-104215.log` | 577 | v30.16: EXT_CSD rev5, USER, 7634944 sektory (123), pojedynczy odczyt PIO 512 B działa (138). HPI jest blokowane programowo (125–128). SDIO enumeruje się (146), identyfikacja i ownership działają (147–150). |
| `PD10-USB-20261210-104341.log` | 2197 | Ten sam v30.16: SD przekazane komputerowi (`PC OWNER / RW`, 408); SDIO/HIF odpowiada (2127–2134), następnie skrypt celowo usuwa urządzenie i odcina zasilanie (2144–2152). |
| `PD10-USB-20261210-231853.log` | 1270 | v31.2: CRC przy CMD6 BUS_WIDTH (24–48), CMD18/DMA `-84` (314, 316), zerowy stan EXT_CSD blokuje recovery (326–334), błędy odczytu sektorów 0–7 (335–348). |
| `build-v31.2-unified.log` | 13 | Zatrzymanie na brakującym `CONFIG_WLAN=y` (13); nie jest testem MMC. |
| `build-v31.2-unified (2).log` | 1419 | Niekompilowalny port Wi-Fi: brak `linux/wakelock.h` (1391), zakończenie make błędem (1395–1418). |
| `build-v31.2-unified (3).log` | 1978 | Kolejne błędy portu API: stddef (456), `rBowFsmInfo` (735), NL80211/testmode i rate table (1603–1606), funkcje asocjacji (1805–1809), date/time (1956–1959). |
| `build-v31.2-unified (4).log` | 1796 | Modpost: brak symbolu `fgIsResetting` (1792). |
| `build-v31.2-unified (5).log` | 1900 | Moduł ARM skompilowany (1797); pakowanie kończy się przekroczeniem 6 MiB Recovery (1889–1900). |
| `build-v32.2-unified.log` | 4287 | Moduły, zImage i minimalny BOOTIMG zostały utworzone; BOOTIMG 4073472/6291456 B (3145, historyczny komunikat packera błędnie nazywa go Recovery). Pełny runtime był poza BOOTIMG (3140). Końcowy błąd pakowania: NUL w celu symlinka (4277–4287), już po weryfikacji katalogu wynikowego (4276). |

### Dostępne zdjęcia błędu

- `image-1796944904520`: ekran `TabletOS v32: BOOT FAILED`, następnie
  `wrong/missing SYSTEM image or loop setup failed`. To zbiorczy błąd stage0;
  sam nie rozróżnia złego offsetu, odczytu, superbloku i konfiguracji loop.
  Widoczny obok `-EPROBE_DEFER` USB oznacza oczekiwanie na dostawcę PHY,
  nie rozpoznaną przyczynę błędu SYSTEM. v32.6 wypisuje osobno nieudany etap
  oraz geometrię/adres odczytu.
- `image-1796944321979`: `ValueError: mode mismatch bin/busybox` podczas
  weryfikacji rozpakowanego SquashFS; kandydat ARM pozostał zachowany.
  To błąd pakowania i praw pliku, nie test kontrolera eMMC. Istniejąca
  poprawka trybu rozpakowywania jest zachowana i sprawdzana regresją;
  nie wracamy do przebudowy kernela w celu naprawienia samego umask.

### Dodatkowe dane stockowe

- `PD10-stock-storage.txt`: stockowy kontroler `mtk-sd.0`, eMMC `M4G1FB`,
  rozmiar logiczny 7606528 sektorów (204–230); SYSTEM `p6` zaczyna się na
  96032 i ma 1048576 sektorów (260–265); boot0 i boot1 mają po 2048 sektorów
  (272–273, 300–301). To zrzut Linux 3.0.13, a nie hosta 5.19.
- `PD10-SD-identify-20261209-161012.txt`: topologia stockowa rozdziela eMMC
  `mtk-sd.0`, SD `mtk-sd.1` oraz radio `mtk-sd.3`. Stockowy nośnik `SA08G`
  ma 15278080 sektorów; późniejsze logi pokazują też `SB08G`. Różnej pojemności
  lub CID różnych kart nie traktujemy jako regresji hosta.
- `PD10-stock-fullport-HKFCCbXo.txt`: tabela partycji stockowego urządzenia
  (121–146) oraz stan modułów stanowią dodatkowe potwierdzenie topologii.
- `PD10-check-report.txt`: kontrola obrazów stockowych; nie dowodzi stabilności
  transferów w nowym kernelu.
- `PD10-stock-hardware-v2-P7yUJUaX.tar.gz`: zrzuty `summary.txt`,
  `radio-on.txt`, `radio-off.txt`, `power-i2c.txt`, `audio-*.txt`, manifesty
  oraz oryginalne moduły/firmware. Służą porównaniu platformy i radia;
  nie zawierają nowego udanego testu zapisu eMMC w wersji 5.19.

SHA-256 plików użytych w tabeli:

```text
39d884199f471c2dddaf92a467e8b3918ddbb01aef6e0d29cd514dd73e7d9027  PD10-USB-20261210-095712.log
ab56d475e0d1973bf5bc168e0f47f3e6686d749ebf0f7b7120e2efe7e5a14861  PD10-USB-20261210-100641.log
6725f93d80c2ae982adc7aef41ebf43a3ddf7d890faa50cc55030dfa14518bf0  PD10-USB-20261210-104215.log
7ee65914e758fcb3b03d0bd5568a0c421a45a8ba27c5157b01d96d214cd544ee  PD10-USB-20261210-104341.log
cfd648120da7eb46b2004a6108f457e207f3b09b3f1141e6e50ad8f1025b2c40  PD10-USB-20261210-231853.log
f786cfebe6a5c0cd76909320608cddcb972bef1462c96945ffc2486d15df11f7  build-v31.2-unified.log
a759a81cfcdee8bb27723ca775231796824f696826c59d654f5ac18fc7135048  build-v31.2-unified (2).log
f1f42ad917b0c41c6788f8adcb49a32ae0b9e17a7bc59aebacbc5eb4249957f8  build-v31.2-unified (3).log
689c73d6dd2fb4f17611ffa9b879403bde3b52c2b61ba692c6d97b4887ccbf02  build-v31.2-unified (4).log
d5c6f47fce8e13b16f89f35d98351a9abda3907f17a1a93c08caba262bb0b0bd  build-v31.2-unified (5).log
675934dcf840298cb32b8612239bb30797be707bc1a54dca109e1cbba7da0997  build-v32.2-unified.log
```

## 3. Mapowanie: trzy różne początki dysku

Referencyjny sterownik MediaTeka oblicza dodatkowy offset w `msdc_get_offset()`
i dodaje go do argumentów CMD17/18/24/25. Kod źródłowy:
[vendor sd.c, commit 7fc283d](https://github.com/Demeterp/w732_kernel_src/blob/7fc283d1e0b00d51748c824ed7f311609211d8fe/mediatek/platform/mt6575/kernel/drivers/mmc-host/sd.c),
linie 2071–2092 i 2232–2269. Nowy `pd10-extra-mmc.c` wysyła argument bez tego
przesunięcia; odpowiada on bezpośrednio sektorowi USER eMMC.

| Przestrzeń | Początek | SYSTEM/ANDROID |
| --- | --- | --- |
| Oryginalny scatter PD10 | Liniowy układ od PRELOADER, obejmujący również obszary eMMC poza USER | `0x034e4000` bajtów |
| Stockowy Android `mmcblk0` | MBR po translacji w vendorowym hoście | sektor `96032`, czyli `0x02ee4000` bajtów względem MBR |
| Nowy host 5.19 | Surowy USER eMMC | `mbr_lba + 96032`, wyznaczone z EXT_CSD |

Scatter umieszcza MBR na `0x00600000`, EBR2 na `0x034e0000` i ANDROID na
`0x034e4000`. Różnica ANDROID−MBR to dokładnie 96032 sektory, zgodnie ze
stockowym sysfs. Nie należy zmieniać oryginalnego scatter na nową wartość RAW.

Dla układu bez skonfigurowanych partycji GP:

```text
boot_bytes = EXT_CSD[226] * 128 KiB        # rozmiar JEDNEJ partycji boot
rpmb_bytes = EXT_CSD[168] * 128 KiB
mbr_lba = (0x00600000 - 2*boot_bytes - rpmb_bytes) / 512
system_lba = mbr_lba + 96032
```

| Rzeczywiste pola EXT_CSD | MBR RAW LBA | SYSTEM RAW LBA | SYSTEM RAW bajty |
| --- | ---: | ---: | --- |
| boot = 1 MiB, RPMB = 0, GP = 0 | 8192 | 104224 | `0x032e4000` |
| boot = 1 MiB, RPMB = 128 KiB, GP = 0 | 7936 | 103968 | `0x032c4000` |

To dwa przypadki regresji, **nie dwa adresy do próbnego wybierania**. Dostępne
logi nie ujawniają wartości `RPMB_SIZE_MULT` urządzenia. Nowy build odczytuje
ją z karty. Nie zgadujemy jej z różnicy 7634944−7606528 sektorów: vendorowy
sterownik blokowy również odejmuje rezerwę od pojemności
([vendor block.c](https://github.com/Demeterp/w732_kernel_src/blob/7fc283d1e0b00d51748c824ed7f311609211d8fe/kernel/drivers/mmc/card/block.c),
linie 1249–1271). To referencyjne źródło innej płyty, więc sama wielkość
rezerwy nie jest wzorcem adresowania PD10.

Referencyjny kod zawiera też składniki GP, lecz nie daje dostatecznej podstawy
do obsługi skonfigurowanych partycji GP na tej płycie. Każdy niezerowy
`GP_SIZE_MULT` jest odrzucany. Dodatkowe warunki to EXT_CSD rev5, surowe
7634944 sektory, niezerowy rozmiar boot, brak ujemnego offsetu i dostęp do USER.

### Kontrakt między hostem a stage0

Host udostępnia tylko do odczytu:

```text
/sys/bus/platform/devices/c1220000.mmc/emmc_layout
```

Przykład formatu, a nie wynik pomiaru nowego builda:

```text
valid=1 raw_sectors=7634944 boot_bytes=1048576 rpmb_bytes=0 gp0_mult=0 gp1_mult=0 gp2_mult=0 gp3_mult=0 mbr_lba=8192 user_partition=0 generation=1
```

Wszystkie 11 kluczy jest obowiązkowe; wartości są dziesiętne. `boot_bytes`
oznacza jedną partycję boot, `user_partition` oznacza pole PARTITION_ACCESS,
a `generation` zwiększa się po rzeczywistym odczycie EXT_CSD lub potwierdzonej
zmianie PARTITION_CONFIG. `valid=0` blokuje wykorzystanie mapy; nieznane
`mbr_lba` jest reprezentowane jako `4294967295`. CMD0 unieważnia mapę.
Migawka sysfs jest chroniona mutexem, więc pola nie pochodzą z różnych odczytów.

Stage0 ma niezależnie odtworzyć wzór i zweryfikować MBR/EBR oraz dokładny
marker zbudowanego SYSTEM, zanim utworzy mapowanie lub uruchomi zapis stanu.
Nie wystarcza odnalezienie dowolnego nagłówka SquashFS w kilku starych adresach.
Szczegóły implementacji stage0 znajdują się w `emmc/layout.h`, `emmc/stage.c`
i testach `emmc/test-layout.c`, `emmc/test-stage-layout.c`.

### Dynamiczna granica zapisu

Nowa funkcja polityki ma sygnaturę kończącą się argumentem **`mbr_lba`**:

```c
pd10_emmc_write_ok_at(enabled, user, blockaddr, cache_off,
                     capacity, op, arg, blksz, blocks, dma, mbr_lba);
```

Host przekazuje `enabled` tylko przy ważnej geometrii oraz dotychczasowych
warunkach tożsamości karty, USER, blokowego adresowania, wyłączonego cache
i braku wcześniejszego błędu zapisu. Granice scratch/state są teraz
`mbr_lba + offset_względem_stockowego_MBR`. Nie ma starego bezwarunkowego
zezwolenia na absolutne sektory 358176/360224. Dopuszczone pozostają wyłącznie
8 sektorów scratch i zakres state; zapis obrazu SYSTEM, tablic partycji,
BOOTIMG, RECOVERY lub danych kalibracji przez tę ścieżkę jest odrzucany.

## 4. Recovery po CMD0: przyczyna i poprawka

W logu v31.2 kolejność jest jednoznaczna:

1. CMD8 poprawnie odczytuje EXT_CSD (14/220).
2. CMD6 BUS_WIDTH `03b70201` i `03b70101` dostaje sprzętowe `-84` z
   `INT=00000400` (24–48).
3. Odczyt CMD18/DMA kończy się `-84` (314, 316).
4. Podczas reinit CMD6 `03af0101` jest odrzucany już lokalnie:
   `ext=0`, `err=-1`, `not sent` (326–333).
5. Core zgłasza nieudany reset (334); odczyty sektorów 0–7 oraz tablicy
   partycji kończą się błędem (335–348).

Docelowy
[Linux mmc.c, commit 9f81a05](https://github.com/arzam16/linux-mt6577/blob/9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce/drivers/mmc/core/mmc.c)
w `mmc_init_card()` porównuje CID starej karty, wybiera ją CMD7, ale odczytuje
EXT_CSD wyłącznie dla nowej karty. Następnie zawsze próbuje przywrócić
ERASE_GROUP_DEF dla odpowiedniej rewizji (1610–1765). To wyjaśnia, dlaczego
samo poprawienie zegara lub DMA nie przywracało działania po pierwszym błędzie.

Po zmianie CMD0 wciąż unieważnia stan. Host porównuje rzeczywistą odpowiedź
CMD2 z zapamiętanym CID; po udanym ponownym CMD7 wykonuje własny **odczyt**
CMD8, bez zagnieżdżonego `mmc_wait_for_req()`. Operacja odbywa się w tym samym
szeregowym workerze. Wymaga pełnych 512 bajtów i zgodnej rewizji/pojemności.
Błąd komendy, CRC danych, krótki odczyt albo inna pojemność pozostawiają
`ext_seen=0` i nieważne mapowanie. Nie zastępujemy odczytu przyjęciem starej
wartości i nie wykonujemy w tej ścieżce żadnego zapisu na nośnik.

## 5. Komendy i zakończenie transferu

W obu hostach, MSDC0/3 i MSDC1, poprawiono:

- **CMD7:** wybór karty używa sprzętowego kodowania R1B; odznaczenie z
  `arg=0` nie oczekuje odpowiedzi. Jest to zgodne ze specjalną obsługą CMD7
  w referencyjnym vendor `sd.c`, tabela odpowiedzi i kod budujący komendę.
- **R1B:** zwolnienie kontrolera nie wystarcza; host sprawdza także linię
  DAT0 w PS[16]. Callback `card_busy` umożliwia core MMC rzeczywiste
  sprawdzenie tej linii podczas oczekiwania na zakończenie operacji.
- **PIO:** po pobraniu ostatnich bajtów FIFO ponownie czytany jest INT.
  Spóźniony DATCRC/DATTO nie może zostać zamieniony w udany odczyt tylko
  dlatego, że wcześniejsza próbka zawierała XFER_COMPL.
- **Diagnostyka:** błąd danych zawiera argument komendy, liczbę i rozmiar
  bloków oraz FIFO. DMA rejestruje również zachowaną migawkę INT sprzed
  kasowania; stary komunikat `INT=0` po kasowaniu utrudniał ocenę źródła błędu.

Host eMMC zgłasza dodatkowo `MMC_QUIRK_BROKEN_HPI`, bo nie implementuje HPI.
Core zna tę informację przed dekodowaniem EXT_CSD. Dawne `-74` dla próby
aktywacji HPI (index161) nie było sprzętowym CRC: log wyraźnie mówił, że CMD6
nie wysłano. Reguła blokująca nieobsługiwane przełączenia pozostaje aktywna.

Zachowano semantyczne zmiany v32.5: maksymalna liczba bloków jest sprawdzana
wobec faktycznego `mmc->max_blk_count`, a konfiguracja bazowa eMMC ma jeden
blok PIO i 1 MHz. Szybszy odczyt wymaga jawnego opt-in i kwalifikacji. Jest to
utrzymana baza porównawcza; sednem v32.6 są poprawki protokołu, adresowania
i recovery. SD nie dostało kolejnej arbitralnej zmiany zegara lub bufora.

## 6. SD i USB: co rzeczywiście wynika z testów

SD jest czytelne w v30.14 i v30.15: działa odczyt FAT oraz test 64 KiB.
W v30.15 test zajmuje około 9.748 s, czyli obserwowane około 6.6 KiB/s.
To wynik podczas równoległego startu sterowników, a nie izolowany benchmark
przepustowości. Daje jednak konkretny dowód problemu wydajności i uzasadnia
mierzenie czasu komend oraz kwalifikację odczytów wieloblokowych.

`PC OWNER / RW` oznacza kontrolowane przekazanie SD do USB Mass Storage.
Lokalne montowanie jest wtedy wstrzymane, aby nie istniało dwóch właścicieli
systemu plików. Komunikat o eksporcie do PC nie dowodzi, że komputer
zamontował kartę albo wykonał udany zapis. Nie ma podstaw, aby samą pauzę
lokalnego odczytu sklasyfikować jako utratę karty SD.

Ważne jest również rozdzielenie hostów: `c1220000.mmc` to eMMC,
`c1230000.mmc` to SD, `c1240000.mmc` to SDIO radia. `mmcblk0`/`mmcblk1`
mogą zamienić kolejność między stockiem a nowym kernelem. Diagnoza i wybór
urządzenia muszą opierać się na topologii/typie/CID, nie samej nazwie bloku.

## 7. SDIO i pozostałe urządzenia w tych logach

Początkowy CMD52 timeout nie jest końcowym wynikiem radia. W v30.16 po nim
następują CMD5, enumeracja, WCIR `00116620` i udane przekazanie ownership.
Późniejsze usunięcie urządzenia jest celową funkcją dawnego skryptu one-shot.
Żaden z tych etapów nie dowodzi połączenia Wi-Fi. W v31.2 kontroler WMT
odpowiada, lecz hostowy kod odrzuca rewizję patcha przed startem SDIO
(`PD10-USB-20261210-231853.log`, 92–93, 189). Szczegóły aktualnych poprawek
radia oraz warunki uznania Wi-Fi/Bluetooth za działające są w macierzy
`DRIVER-STATUS-v32.6.md`.

Podobnie G2D copy/blend oznacza akcelerację 2D; postęp DMA audio nie oznacza
działającego toru analogowego; poprawne ładowanie modułu nie jest pomiarem
fizycznego urządzenia. Audyt 3D jest w `GPU-AUDIT-v32.6.md`.

## 8. Regresje uruchomione lokalnie

`storage/test-msdc-protocol.py` wycina i kompiluje rzeczywiste funkcje C
obu hostów, następnie wykonuje je z deterministycznym MMIO. Nie jest to
zastąpienie funkcji modelem napisanym od nowa. Sprawdzono:

- poprawny odczyt PIO, późny CRC po ostatnim FIFO, krótki FIFO, timeout
  i ogon 3-bajtowy; kodowanie odpowiedzi CMD7/R1/R2/R3;
- rzeczywisty dekoder EXT_CSD, oba przykłady RPMB, każdy bajt pola GP,
  niepoprawną rewizję/pojemność/boot size i niewłaściwą partycję;
- rzeczywisty helper reinit: invalidacja CMD0, brak zgodnego CID,
  świeży CMD8, pominięcie zbędnego ponownego odczytu, brak zapisu,
  odrzucenie timeoutu/CRC/krótkiego odczytu/innej pojemności;
- pominięcie tego helpera dla SDIO, nowej karty, odznaczenia i innej komendy.

`emmc/test-write-policy.c` porównuje funkcję z niezależnym 64-bitowym
wyliczeniem granic. Przeszło **140378112 kombinacji** flag, komend, geometrii,
rozmiarów i adresów. Są jawne regresje błędnych dawnych adresów absolutnych,
przepełnienia mapy i pomylonej stockowej pojemności 7606528.

Polecenia od katalogu `current/payload`:

```sh
python3 storage/test-msdc-protocol.py
cc -std=c99 -O2 -Wall -Wextra -Werror emmc/test-write-policy.c -o /tmp/pd10-write-policy-test
/tmp/pd10-write-policy-test
```

Wynik: PASS. To wykonanie na hoście, nie test fizycznej magistrali. Pełny
cross-build ARM, weryfikacja nowego obrazu i test na urządzeniu są odrębnymi
etapami; wyniki starych buildów nie są wynikami v32.6.

## 9. Dane potrzebne z następnego uruchomienia

Jedno kolejne uruchomienie powinno dostarczyć kompletną linię `emmc_layout`,
przeliczony adres SYSTEM, wynik sprawdzenia MBR/EBR i markera oraz log
odczytu. Pozwoli to potwierdzić konkretną geometrię bez testowania kilku
adresów po kolei. Przy następnym błędzie transportu log musi zawierać opcode,
arg, bloki, rozmiar, INT sprzed kasowania, STS, FIFO i PS. Dopiero te dane
rozstrzygną, czy pozostaje błąd odpowiedzi, danych, stanu karty czy magistrali.

Udany pojedynczy CMD17 nie jest kwalifikacją pełnego SYSTEM ani zapisu.
Do oceny SD potrzebne są osobne wyniki lokalnego RO i przekazania do PC;
do oceny eMMC osobno integralność obrazu, powrót po reinit i ograniczony
zapis stanu. Zegara, szerokości i DMA nie należy zmieniać jednocześnie,
bo uniemożliwia to wskazanie przyczyny kolejnej regresji.
