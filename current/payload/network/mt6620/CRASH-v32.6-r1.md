# MT6620: Oops przy pierwszej komendzie firmware — v32.6-r1

## Wynik analizy

Przyczyną zidentyfikowanego Oops jest zerowy **wskaźnik docelowy** kopii
komendy firmware. Port wyłącza `CFG_SDIO_TX_AGG`, a przypięty kod vendora
przypisuje `rTxCtrl.pucTxCoalescingBufPtr` tylko przy włączonej agregacji.
`nicTxInitCmd` korzysta z tego wskaźnika bezwarunkowo. Bufor wspólny jest
wcześniej alokowany; brakowało przypisania go do kontrolera TX.

Poprawka w `port.py:port_tx_coalescing_buffer` usuwa ten warunek przy
inicjalizacji wskaźnika. Agregacja nadal jest wyłączona. Rozmiary buforów,
zegar hosta, SDIO block size, mapowanie pamięci i algorytm pobierania firmware
pozostają dotychczasowe.

## Dowody z urządzenia

Materiał: `PD10-USB-20261211-070133.log`, 1812 wierszy,
SHA-256 `2d5a96de71b628169a0a7711b8c5c7bd65fb7e4da0fd857a2b3c35a3de3a433a`.
Kolejne sekcje tego pliku powtarzają ten sam Oops z tymi samymi znacznikami
czasu; nie są dowodem osobnych prób uruchomienia.

| Miejsce | Obserwacja | Wniosek |
| --- | --- | --- |
| wiersze 10–12 | ID `6620/8a11/8a10`, zaakceptowany `mt6620_patch_e3_hdr.bin`, 43 fragmenty i `WMT READY` | W tym uruchomieniu WMT przechodzi wcześniejszą blokadę rozpoznania rewizji. |
| 343–350 | `r0=00000000`; jądro opisuje r0 jako NULL; r1 wskazuje obszar vmalloc zaalokowany przez `nicAllocateAdapterMemory` | Wskazany przez rejestry problem dotyczy celu kopii. Sama informacja o vmalloc źródła nie dowodzi błędnego mapowania. |
| 345–346 | Zachowana długość `0x818`, czyli 2072 bajty | Zgadza się z pełną komendą download: nagłówek 8 + nagłówek danych 16 + fragment firmware 2048 bajtów. |
| 393–397 | `mmiocpy → nicTxInitCmd → wlanImageSectionDownload → wlanAdapterStart → wlanProbe` | Awaria następuje podczas kopiowania komendy przed jej wysłaniem do HIF. |
| 416 | Instrukcja przy błędzie: `e8a05378` | ARM `STMIA r0!, {...}` zapisuje przez zerowy rejestr bazowy r0. |
| 418 | `Native WLAN module failed; no synthetic netdev` | Brak dowodu zarejestrowania używalnego WLAN, skanowania lub asocjacji. |

Pierwsze wiersze nagłówka Oops, w tym pełny opis wyjątku i PC, nie znalazły
się w eksporcie ograniczonym do końca dmesg. Diagnoza opiera się na zachowanym
zestawie rejestrów, instrukcji, stosie i odtworzeniu błędu w rzeczywistych
funkcjach źródłowych. Nie przypisujemy brakującego kodu wyjątku ani adresu
z nagłówka, którego w pliku nie ma.

### Dlaczego nazwa `mmiocpy` nie wskazuje błędu MMIO

W użytym kernelu ARM `arch/arm/lib/memcpy.S:56–66` umieszcza `__memcpy`,
`mmiocpy` i `memcpy` przy tym samym wejściu do `copy_template.S`. To alias
zwykłej kopii pamięci. Vendor `gl_kal.h:305` definiuje `kalMemCopy` jako
`memcpy`. Zmiana na inną funkcję MMIO ani zamiana vmalloc na kmalloc nie
rozwiązałyby brakującego przypisania wskaźnika.

## Ścieżka w przypiętych źródłach

Vendor: `MediaTek-Connectivity/mt6620` przy rewizji
`ebc1b2bf704c79438b277c673d411fc6258be6a6`.

- [`nic/nic_tx.c`](https://github.com/MediaTek-Connectivity/mt6620/blob/ebc1b2bf704c79438b277c673d411fc6258be6a6/kernel/drivers/staging/mtk_wcn_combo/drv_wlan/mt6620/wlan/nic/nic_tx.c),
  wiersze 98–100: przypisanie wskaźnika otoczone `#if CFG_SDIO_TX_AGG`;
  1377–1399: bezwarunkowy odczyt tego wskaźnika i `kalMemCopy`;
  1401: sprawdzenie rozmiaru przez `ASSERT` dopiero po kopii.
  Git blob SHA-1: `75cb21021ef0e172146ad74348f0deb51d1969e3`.
- [`nic/nic.c`](https://github.com/MediaTek-Connectivity/mt6620/blob/ebc1b2bf704c79438b277c673d411fc6258be6a6/kernel/drivers/staging/mtk_wcn_combo/drv_wlan/mt6620/wlan/nic/nic.c),
  196–216: alokacja wspólnego bufora, sprawdzenie NULL i przerwanie przy
  nieudanej alokacji. Alokacja nie jest uzależniona wyłącznie od TX_AGG.
- [`include/config.h`](https://github.com/MediaTek-Connectivity/mt6620/blob/ebc1b2bf704c79438b277c673d411fc6258be6a6/kernel/drivers/staging/mtk_wcn_combo/drv_wlan/mt6620/wlan/include/config.h),
  239–253: Linux zachowuje `CFG_TX_BUFFER_IS_SCATTER_LIST=1`, zatem wspólny
  bufor nadal istnieje po wyłączeniu agregacji TX. `Port.config()` zachowuje
  ten wybór i ustawia `CFG_SDIO_TX_AGG=0`.
- [`common/wlan_lib.c`](https://github.com/MediaTek-Connectivity/mt6620/blob/ebc1b2bf704c79438b277c673d411fc6258be6a6/kernel/drivers/staging/mtk_wcn_combo/drv_wlan/mt6620/wlan/common/wlan_lib.c),
  329–365: alokacja i jej sprawdzenie poprzedzają `nicTxInitialize`;
  2150–2162: długość komendy download;
  2209–2214: wysłanie jej przez `nicTxInitCmd`.
- [`os/linux/include/gl_kal.h`](https://github.com/MediaTek-Connectivity/mt6620/blob/ebc1b2bf704c79438b277c673d411fc6258be6a6/kernel/drivers/staging/mtk_wcn_combo/drv_wlan/mt6620/wlan/os/linux/include/gl_kal.h),
  213–245 i 305: obsługa `VIR_MEM_TYPE` przez vmalloc oraz definicja kopii.
- [`arch/arm/lib/memcpy.S`](https://github.com/arzam16/linux-mt6577/blob/9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce/arch/arm/lib/memcpy.S),
  kernel `arzam16/linux-mt6577@9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce`,
  56–66: aliasy wejścia do kopiowania pamięci.

## Zakres poprawki

1. `nicTxInitialize` zawsze przypisuje wcześniej zaalokowany bufor do
   `pucTxCoalescingBufPtr`. Korzysta z niego także zwykły TX bez agregacji.
2. `nicTxInitCmd` odrzuca NULL, niepoprawną klasę TC, zbyt krótki nagłówek,
   długość przekraczającą pole HIF i brak miejsca na długość zaokrągloną
   do czterech bajtów. Kontrola odbywa się przed zmianą nagłówka, kopią
   oraz dostępem do HIF i działa bez vendorowych `ASSERT`.
3. Ewentualne 1–3 bajty dopełnienia DWORD są zerowane, aby nie wysyłać
   końcówki poprzedniej zawartości wspólnego bufora.

Transformacja nadal wymaga dokładnego dopasowania przypiętych źródeł;
nie jest cichym zastępowaniem tekstu w dowolnej wersji sterownika.
Granica tej poprawki kończy się na lokalnej funkcji TX. Nie zmieniono
vendorowej obsługi ACK, timeoutów ani pozostałych błędów magistrali.

## Testy i ograniczenia

`python3 network/mt6620/test-tx-buffer.py` uruchamia siedem testów hosta.
Fixture zawiera niezmienione funkcje `nicTxInitialize` i `nicTxInitCmd`
z powyższego pliku vendora oraz jego informacje licencyjne. Produkcyjna
transformacja `port.py` jest stosowana do tych funkcji przed kompilacją.
Model granicy dostarcza typy, bookkeeping kolejek i obserwację HIF;
nie zastępuje testowanych funkcji ich kopią napisaną na potrzeby testu.

- Oryginalny kod przy `CFG_SDIO_TX_AGG=0` odtwarza próbę kopii pod NULL
  przed pierwszym HIF; test rejestruje ją i kończy kodem 97.
- Kontrola oryginalnego kodu przy `CFG_SDIO_TX_AGG=1` przechodzi ten sam
  przypadek pakietu 2072 bajtów.
- Poprawiony kod przechodzi przy obu ustawieniach agregacji, w tym komendę
  2072 bajtów, każdy z 4085 poprawnych rozmiarów 8–4092 bajtów oraz kontrolę
  zawartości HIF, dopełnienia i ochronnych obszarów pamięci.
- Piętnaście przypadków błędnych wskaźników, klasy TC i rozmiarów dla
  każdego ustawienia agregacji kończy się błędem bez zmiany nagłówka,
  kopii i wywołania HIF.

Wszystkie siedem testów zakończyło się PASS. Istniejące `test-port.py`
i `test-connect.py` również zakończyły się PASS. Transformację dodatkowo
zastosowano do całego pobranego `nic_tx.c`; fragmenty fixture porównano
z przypiętymi funkcjami źródłowymi.

To weryfikacja logiki C na hoście. Nie stanowi wyniku nowej kompilacji
modułu ARM, pobrania firmware przez fizyczne SDIO, skanowania, WPA2, DHCP
ani działania Bluetooth. Następny start urządzenia musi potwierdzić,
że sterownik przechodzi za ten punkt inicjalizacji.

## Porównanie z wcześniejszymi logami

`PD10-USB-20261210-231853.log:92–96` zatrzymywał inicjalizację wcześniej:
po identyfikacji `8a11/8a10` występowało `unsupported exact patch revision`.
W obecnym logu WMT przechodzi i wykonywana jest rzeczywista ścieżka
firmware WLAN, która ujawniła opisaną wadę portu.

`PD10-USB-20261210-104215.log:147–150` potwierdzał odczyt HIF
`WCIR=00116620` i ownership, a `:401,474` oraz
`PD10-USB-20261210-104341.log:402,475` dokumentowały celowe odłączenie SDIO
po jednorazowej próbie. Te logi nie sprawdzały późniejszej ścieżki komend
firmware z bieżącego sterownika. Nie potwierdzają skuteczności korekt
taktowania w odniesieniu do tego Oops.
