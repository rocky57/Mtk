# MT6620: rzeczywisty kod sterownika w testach modelu r4

## Zakres i wynik

Wykonano **15/15 grup testów hostowych PASS**, także z AddressSanitizer
i UndefinedBehaviorSanitizer. Test kompiluje 15 funkcji z przypiętego kodu
MediaTek, siedem oryginalnych makr HAL i oryginalny nagłówek HIF TX.
Nakłada te same zmiany, których używa produkcyjny `port.py`, i podłącza
operacje SDIO do rzeczywistego pliku `pd10-mt6620.c` z overlay QEMU.

To wykonanie kodu C na hoście. Nie oznacza uruchomienia całego `wlan.ko`,
firmware MT6620, pełnego QEMU ani połączenia radiowego. Linuxowy MMC/SDIO
host i klient laboratoryjny mają odrębne testy gościa.

## Dwie poprawki produkcyjnego portu

| Funkcja | Odtworzony błąd | Zachowanie po poprawce | Dowód regresyjny |
|---|---|---|---|
| `wlanImageSectionDownloadStatus` | Konsument akceptował odpowiedź ACK mającą osiem otrzymanych bajtów, ale deklarującą w nagłówku długość zero lub siedem; nie sprawdzał też dolnej granicy długości przed odczytem statusu. | Wymaga dokładnie ośmiu otrzymanych i ośmiu zadeklarowanych bajtów oraz sprawnej magistrali po odbiorze. | Oryginalny kod przyjmuje niespójny ACK; poprawiony odrzuca długości zadeklarowane 0–7 i 9, odpowiedzi krótsze niż 8 i za duże. Poprawny ACK nadal przechodzi. |
| `nicRxWaitResponse` | Makro `HAL_PORT_RD` ustawia `fgIsBusAccessFailed`, lecz nie zmienia lokalnego `fgResult`. Funkcja sprawdzała tylko `fgResult` i potrafiła zwrócić sukces oraz długość 8 po nieudanym odczycie. | Zeruje długość wyniku i sprawdza błąd magistrali oraz usunięcie karty przed operacją i po odczytach rejestru/portu. | Oryginalny kod po wymuszonym błędzie odczytu zwraca sukces i długość 8 bez zmiany bufora. Poprawiony zwraca błąd i długość zero; bufor pozostaje niezmieniony. |

Zmiany wprowadza `current/payload/network/mt6620/port.py`, funkcje
`port_fw_download_status` i `port_rx_wait_response`. Obie są wywoływane
przez produkcyjny `Port.run()`. Nie zmieniają taktowania, pinów, NVRAM,
oprogramowania radia ani parametrów zasilania.

Nie ma dowodu, że te dwa nowe błędy spowodowały konkretny dotychczasowy
problem fizycznego PD10. Są odtworzonymi błędami obsługi odpowiedzi i
niepowodzeń transportu. Wcześniejszy błąd pustego wskaźnika bufora TX ma
osobną regresję: oryginalny `nicTxInitialize` przy wyłączonej agregacji
kończy test przed pierwszym zapisem SDIO. Wcześniejsza poprawka tego
wskaźnika zostaje zachowana.

## Co rzeczywiście wykonują testy

- **Pełna sekwencja pobierania obrazu:** vendorowe
  `wlanImageSectionDownload`, `wlanCRC32`, `nicTxInitCmd`,
  `nicRxWaitResponse` i `wlanImageSectionDownloadStatus` przesyłają
  159 280 syntetycznych bajtów w 78 porcjach, po czym
  `wlanConfigWifiFunc` wysyła START. Test porównuje każdy bajt zapisany
  w modelu, długości, padding i brak READY przed końcem. Jest wykonywany
  z agregacją TX wyłączoną i włączoną. Model nie wykonuje przesłanych
  bajtów jako kodu ani nie sprawdza kryptograficznie rzeczywistego firmware.
- **Kredyty:** faktyczne `nicTxAcquireResource`, `nicTxPollingResource`,
  `nicTxReleaseResource` i funkcje resetu liczników odczytują WTSR modelu.
  Osobny przypadek sprawdza ograniczoną liczbę prób przy braku kredytów.
- **Normalne polecenia runtime:** faktyczne `nicTxCmd` wysyła 54 polecenia
  obejmujące sześć klas TC i dziewięć rozmiarów 8–4092 B. Test sprawdza
  bajty nagłówka i danych, właściwy port TX, zwrot kredytu do właściwej
  klasy i brak wymyślonej odpowiedzi firmware. Obejmuje zwykłą gałąź
  poleceń; gałęzie ramek security/management są kompilowane, lecz nie
  wykonywane. Zewnętrzne operacje tych dwóch gałęzi kończą test błędem,
  jeśli zostałyby przypadkowo wywołane.
- **Odbiór runtime:** faktyczne `nicRxWaitResponse` oraz produkcyjna
  implementacja `kalDevPortRead` odbierają dane z obu portów, m.in.
  255/256/257 i 511/512 B. Ochronne bajty wokół bufora potwierdzają,
  że padding SDIO nie wycieka poza właściwą długość. Za mały bufor
  nie powoduje odczytu portu; następny poprawny odczyt odbiera ten sam
  oczekujący pakiet. Wstrzyknięte dane są rekordami testowymi, nie
  ramkami odebranymi z routera.
- **Odmowy i awarie:** niezgodny numer sekwencyjny/EID/status ACK,
  CRC firmware, brak ACK, niewłaściwa długość ACK, błąd odczytu,
  usunięta karta, brak alokacji, nieprawidłowa pojemność bufora i
  nieprawidłowy rozmiar bloku zatrzymują daną operację.

Kod `kalDevPortRead` i `kalDevPortWrite` nie jest przepisany osobno na
potrzeby testu: runner pobiera dokładne stałe treści tych funkcji z
produkcjnego `Port.sdio`. Granica `sdio_readsb`/`sdio_writesb` wywołuje
model. Czas, alokacje, kolejki i blokady kernela są zastąpione jawnymi
implementacjami hostowymi. Zatem wynik nie weryfikuje synchronizacji
między wątkami ani planisty Linuksa.

## Weryfikacja podłączenia zmian

Przy przygotowaniu wykonano pełne `Port.run()` na 18 rzeczywistych
plikach źródłowych używanych przez transformacje, pobranych z tej samej
przypiętej rewizji. Każdy wejściowy Git blob SHA-1 został sprawdzony.
Obie nowe poprawki znalazły się w wynikowych `common/wlan_lib.c` i
`nic/nic_rx.c`. Pozostałe transformacje również zakończyły się poprawnie.
To kontrola całego przebiegu transformacji, nie kompletne drzewo kernela
ani kompilacja modułu ARM.

Ponownie wykonano istniejące `test-port.py` — PASS i siedem testów
`test-tx-buffer.py` — PASS. Pełny build modułu ARM, boot w QEMU i
testy fizyczne są osobnymi bramkami; nie zastępujemy ich wynikiem hosta.

Uruchomienie lokalne:

```sh
python3 emulation/qemu/tests/test-wifi-vendor.py
python3 emulation/qemu/tests/test-wifi-vendor.py --sanitize
```

W lokalnym wariancie sanitizera wyłączono LeakSanitizer ze względu na
ograniczenia środowiska; wykrywanie naruszeń pamięci i undefined behavior
pozostało aktywne. Oczekiwany błąd starego wskaźnika jest przechwytywany
przed kopiowaniem do NULL; sam test nie musi doprowadzać do awarii procesu.

## Źródła i integralność

Rewizja: `MediaTek-Connectivity/mt6620@ebc1b2bf704c79438b277c673d411fc6258be6a6`.
Manifest `tests/fixtures/wifi-vendor-provenance.json` podaje ścieżki,
Git blob SHA-1 i SHA-256 każdej niezmienionej funkcji oraz makra.
Runner sprawdza te hashe przed zaliczeniem zestawu.

- [TX, zasoby i polecenia](https://github.com/MediaTek-Connectivity/mt6620/blob/ebc1b2bf704c79438b277c673d411fc6258be6a6/kernel/drivers/staging/mtk_wcn_combo/drv_wlan/mt6620/wlan/nic/nic_tx.c).
- [Oczekiwanie na odpowiedź RX](https://github.com/MediaTek-Connectivity/mt6620/blob/ebc1b2bf704c79438b277c673d411fc6258be6a6/kernel/drivers/staging/mtk_wcn_combo/drv_wlan/mt6620/wlan/nic/nic_rx.c).
- [Przesyłanie firmware i potwierdzenia](https://github.com/MediaTek-Connectivity/mt6620/blob/ebc1b2bf704c79438b277c673d411fc6258be6a6/kernel/drivers/staging/mtk_wcn_combo/drv_wlan/mt6620/wlan/common/wlan_lib.c).
- [Makra HAL](https://github.com/MediaTek-Connectivity/mt6620/blob/ebc1b2bf704c79438b277c673d411fc6258be6a6/kernel/drivers/staging/mtk_wcn_combo/drv_wlan/mt6620/wlan/include/nic/hal.h).
- [Formaty init](https://github.com/MediaTek-Connectivity/mt6620/blob/ebc1b2bf704c79438b277c673d411fc6258be6a6/kernel/drivers/staging/mtk_wcn_combo/drv_wlan/mt6620/wlan/include/nic_init_cmd_event.h).
- [Format poleceń runtime](https://github.com/MediaTek-Connectivity/mt6620/blob/ebc1b2bf704c79438b277c673d411fc6258be6a6/kernel/drivers/staging/mtk_wcn_combo/drv_wlan/mt6620/wlan/include/nic_cmd_event.h).

Pełne STA wymaga dalszej implementacji zachowań firmware, m.in. odpowiedzi
na zapytania o możliwości/MAC, wyników skanowania, zdarzeń połączenia i
przesyłania danych. Ten zestaw nie zgłasza `wlan0`, skanowania, WPA/DHCP
ani połączenia z AP jako sprawdzonych funkcji.
