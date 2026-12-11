# MTK PD10: Wi-Fi SDIO/HIF w QEMU, r4

Data: 2026-12-11. Baza repozytorium: `rocky57/Mtk` commit
`683e2bcc24c1ace156c6f1d8e37ec3b703525d84` (poprawka raportowania r3).

## Co dodano

Model MSDC3 przy `0xc1240000` udostępnia funkcję SDIO `037a:020a`.
Obsługuje CMD5/3/7, CMD52 i CMD53, CCCR/FBR/CIS, włączanie funkcji,
rozmiar bloku, R5, odrębne transfery bajtowe i blokowe oraz błędy zakresu.
Kontroler przesyła dane przez istniejące FIFO PIO. Częściowy zapis nie
zatwierdza pakietu; reset kontrolera pozwala ponowić transfer bez pozornego
zresetowania całego układu. CMD53 kończy się bez komendy CMD12 wymaganej
przez wieloblokowe transfery kart pamięci.

Model MT6620 sprawdza ownership, inicjalizację HIF, adresy i kolejność
fragmentów, długości, padding i CRC32. Przechowuje odebrane bajty obrazu,
zwraca właściwe ACK i pozwala przejść do READY dopiero po pełnym obrazie
159280 B oraz prawidłowym START. Weryfikacja obejmuje 78 fragmentów po
maksymalnie 2048 B. Nie jest to wykonanie kodu firmware na emulowanym CPU
MT6620 ani kryptograficzne uwierzytelnianie firmware.

Kolejki TX/RX zachowują dane, długości i klasę ruchu, mają skończoną
pojemność oraz liczniki zwracanych kredytów. Testy obejmują dwa porty RX,
porty TX zgodne z klasą ruchu, statusy read-clear/W1C i maski przerwań.
Jawny tryb `wifi-loopback=on` umożliwia przesłanie zarezerwowanego pakietu
laboratoryjnego `CID=0xfe`, z oznaczeniem `PD10LAB\0`, przez TX do RX.
Domyślnie jest wyłączony. Nie odpowiada na komendy skanowania, łączenia
ani WPA fikcyjnym sukcesem.

Szczegóły protokołu, ograniczenia i fault injection: [MT6620-MODEL.md](MT6620-MODEL.md).

## Cztery zakresy sprawdzenia

| Zakres | Kod wykonywany przez test | Co oznacza wynik |
|---|---|---|
| Model HIF | Faktyczny `pd10-mt6620.c`, osobne wektory CRC i pakietów | Spójność kontraktu karty, kolejki, błędy, reset |
| Kontroler i transport | Faktyczny MSDC + MT6620, MMIO/FIFO/timery przez adapter hostowy oraz osobny qtest QEMU | Przeniesienie pełnych danych, brak przedwczesnego completion, R5, busy, IRQ |
| Kod producenta | Przypięte funkcje TX/FW/RX i makra HAL, transformacje z produkcyjnego `port.py`, natywne ciała transportu SDIO | Faktyczne składanie pakietów, obsługa kredytów, ACK i błędów odczytu |
| Gość Linux | Niezmieniony `pd10-extra-mmc.c`, Linux SDIO core i osobny klient laboratoryjny | Enumeracja, CMD52/CMD53, blok 256, firmware/ACK, dwa transfery i callback Linux IRQ polling |

Każdy zakres ma osobne bramki. Adaptery hostowe nie zastępują kompilacji
pełnego QEMU, qtest ani startu kernela ARM. Wynik opublikowanego starego
Actions nie jest przepisywany na wynik nowego modelu.

## Poprawki w produkcyjnym porcie Wi-Fi

Testy rzeczywistych funkcji wykazały dodatkowe problemy w obsłudze błędów:

1. `wlanImageSectionDownloadStatus()` sprawdzało typ zdarzenia, numer
   sekwencji i status, ale nie wymagało zgodnej długości odpowiedzi.
   Odpowiedź mająca faktycznie 8 B i deklarująca 0 lub 7 B mogła przejść.
   Port wymaga teraz dokładnie 8 odebranych i 8 zadeklarowanych bajtów
   oraz sprawdza stan błędu magistrali po odczycie.
2. `nicRxWaitResponse()` mogło zwrócić sukces i niezerową długość mimo
   nieudanego odczytu portu: użyte makro HAL ustawiało globalny stan awarii,
   a lokalne `fgResult` pozostawało prawdziwe. Port sprawdza wynik transportu
   po wywołaniu HAL i zeruje długość wyjściową, zanim rozpocznie oczekiwanie.

Te zmiany są ograniczone do kontroli wyników istniejących operacji.
Nie modyfikują taktowania, rozmiarów buforów, NVRAM ani sekwencji WMT.
Testy uruchamiają oryginalną i poprawioną funkcję: poprzednia wersja
przyjmuje błędny wynik, poprawiona go odrzuca. Nadal wykonywana jest
regresja wcześniejszego NULL bufora TX z `nicTxInitCmd`.

## Co wykonuje gość

Laboratoryjny DT dodaje MSDC3, stałe źródło zegara 32 kHz i jawny programowy
provider trzech linii GPIO. Dzięki temu oryginalna funkcja zasilania w
sterowniku hosta wykonuje własne set/get/delay bez zmian. Wartości GPIO
są przechowywane programowo: nie sprawdzają napięć, PMIC ani fizycznego
resetu radia. WMT/STP nie jest emulowane.

Osobny klient `pd10-qemu-sdio` testuje transport. Korzysta z produkcyjnego
nagłówka formatu firmware, lecz generuje jawnie syntetyczne dane. Po
teście zwalnia IRQ, ownership i funkcję SDIO, sprawdzając również błędy
sprzątania. Wynik trafia do tylko-do-odczytu parametru sysfs; PID1 sprawdza
konkretne liczniki i dopiero potem emituje pełne rekordy kmsg.

Pozytywny boot wymaga 17 znaczników: dotychczasowe storage/timer/PID1
oraz osiem dotyczących SDIO/HIF. Dwa dodatkowe starty z błędami
`ownership-timeout` i `fw-no-ready` muszą zakończyć się dokładną fazą i
kodem `-ETIMEDOUT`, po zaliczeniu storage. Ich terminal to `EXPECTED_FAIL`,
nie zwykły PASS. Nieoczekiwany sukces, inna przyczyna lub brak wyników
zatrzymuje workflow.

## Actions, cache i artefakty

Workflow `PD10 QEMU laboratory` zawiera testy hostowe, następnie 17
wcześniejszych testów urządzeń i 13 nowych scenariuszy SDIO/HIF przez
rzeczywisty qtest. Po kompilacji kernela wykonuje trzy opisane uruchomienia.
Binarne artefakty publikuje dopiero po przejściu wszystkich bramek. Logi i
raporty JSON pozostają dostępne również przy błędzie.

Cache jest włączony: nowe pliki modelu, instalator i wersja r4 zmieniają
hash cache QEMU, a wspólny ccache nadal wykorzystuje wcześniejszą pracę
kompilatora. Wersje QEMU i Linuksa pozostają przypięte do tych samych commitów.

## Granice tego wyniku

Nie ma jeszcze pełnego uruchomienia `wlan_mt6620.ko` w modelu wraz z całym
stanem firmware dla scan/connect, cfg80211, WPA i DHCP. Wybrane rzeczywiste
funkcje tego sterownika są uruchamiane w testach C; gość używa osobnego
klienta diagnostycznego i rzeczywistego hosta SDIO. Model nie tworzy
zastępczego `wlan0` przez virtio-net.

Nie ma walidacji anteny, zakłóceń, zasięgu, koegzystencji Wi-Fi/BT,
kalibracji konkretnej płyty, uśpienia radia ani fizycznych czasów przesyłu.
Końcowy test na PD10 nadal musi obejmować firmware, skanowanie, WPA,
adres IP, obustronny transfer i ponowne połączenie. Nie da się przeliczyć
liczby zaliczonych scenariuszy na „90% pewności działania” fizycznego Wi-Fi.

## Źródła

- [MT6620: przypięty kod producenta](https://github.com/MediaTek-Connectivity/mt6620/tree/ebc1b2bf704c79438b277c673d411fc6258be6a6).
- [Rejestry HIF](https://github.com/MediaTek-Connectivity/mt6620/blob/ebc1b2bf704c79438b277c673d411fc6258be6a6/kernel/drivers/staging/mtk_wcn_combo/drv_wlan/mt6620/wlan/include/nic/mt6620_reg.h).
- [Protokół firmware w wlan_lib.c](https://github.com/MediaTek-Connectivity/mt6620/blob/ebc1b2bf704c79438b277c673d411fc6258be6a6/kernel/drivers/staging/mtk_wcn_combo/drv_wlan/mt6620/wlan/common/wlan_lib.c).
- [Referencyjna mapa IRQ MT6575, wariant bez FPGA](https://github.com/Demeterp/w732_kernel_src/blob/7fc283d1e0b00d51748c824ed7f311609211d8fe/mediatek/platform/mt6575/kernel/core/include/mach/mt6575_irq.h).
- Produkcyjne źródła repo: `pd10-extra-mmc.c`, `pd10-mt6620-proto.h`,
  `pd10-sdio-runtime.h`, `current/payload/network/mt6620/port.py`.
- `tests/fixtures/wifi-vendor-provenance.json` przypisuje wykorzystane
  funkcje i makra do commitów, plików oraz hashy.
- `validation.json` zawiera wyniki wykonanych sprawdzeń i wyraźnie wskazuje
  niewykonane jeszcze pełne buildy/uruchomienia nowej wersji.
