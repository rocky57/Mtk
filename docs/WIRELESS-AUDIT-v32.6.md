# MT6620: audyt Wi-Fi i Bluetooth, v32.6

Data: 2026-12-11. Dotyczy źródeł w `current/payload/`. Wyniki testów hosta
oznaczają sprawdzenie kodu i protokołu na modelu. Nie zastępują uruchomienia
nowego obrazu na PD10.

## 1. Co rzeczywiście pokazują otrzymane logi

Najpóźniejszy log urządzenia zatrzymuje uruchamianie radia na doborze poprawki
WMT, jeszcze przed uruchomieniem SDIO dla właściwego sterownika Wi-Fi.
Dlatego kolejna zmiana zegara SDIO lub wielkości bufora nie usuwa tej konkretnej
przyczyny. Wcześniejsze wyniki HIF potwierdzają odczyt układu i przejęcie jego
rejestrów; nie dokumentują połączenia z punktem dostępowym.

| Materiał | Dowód | Znaczenie |
| --- | --- | --- |
| `PD10-USB-20261210-095712.log`, wpisy CMD52 oraz `new SDIO card` | Początkowe CMD52 kończą się `-110`, a dalsza enumeracja rozpoznaje kartę SDIO. | Sam timeout w początkowej sekwencji nie dowodzi uszkodzenia całego radia. |
| `PD10-USB-20261210-100641.log`, sekcja MSDC3/SDIO | Kolejny etap prób hosta i enumeracji; brak potwierdzonej asocjacji WPA i dzierżawy DHCP. | To nadal diagnostyka magistrali, nie pomiar działającej sieci. |
| `PD10-USB-20261210-104215.log:147–150` | `WCIR=00116620`, `chip=6620`, `ready=0`, następnie `ownership PASS`. | Działa odczyt HIF i przejęcie własności; WLAN firmware nie jest w tym wpisie gotowy. |
| `PD10-USB-20261210-104215.log:401,474` i `PD10-USB-20261210-104341.log:402,475` | `one-shot SDIO probe finished; SDIO detached`. | Wersja diagnostyczna sama odłączała urządzenie po próbie. Nie mogła utrzymywać połączenia Wi-Fi. |
| `PD10-USB-20261210-231853.log:92–96` | MT6620 odpowiada: HVR `8a11`, ROM `8a10`; program zgłasza `unsupported exact patch revision`; WLAN czeka na sterownik. | Problem dotyczy tablicy rewizji WMT. |
| Ten sam log, `:188–190` | `WMT init failed; not starting SDIO`. | Brak WLAN jest w tym uruchomieniu skutkiem wcześniejszego błędu WMT. Nie ma podstaw do diagnozy WPA/DHCP z tego przebiegu. |
| `build-v32.2-unified.log:3059–3062,3092` | Zbudowano `wlan_mt6620.ko`, test pakowania widzi programy WPA/DHCP. | Potwierdzenie wcześniejszej kompilacji i zawartości obrazu; nie potwierdzenie działania na urządzeniu. |
| Stock `radio-on.txt:1–14` oraz sekcje modułów `radio-on.txt`/`radio-off.txt` | Usługa WLAN stock raportuje `running`, funkcja SDIO ma ID `037a:020a`; obecne są moduły WLAN, WMT, STP i BT. | Przydatne dane o sprzęcie i architekturze stock. Nie są testem obecnego sterownika ani parowania Bluetooth. |

Przejrzano także kolejne logi kompilacji v31.2 oraz raporty stock storage,
fullport i identyfikacji SD. Ich błędy kompilacji i dane pamięci nie zawierają
wyniku sprzętowego WPA2, DHCP ani BlueZ. Audyt pamięci jest opisany osobno
w `STORAGE-AUDIT-v32.6.md`.

Mapowanie fizycznego E4 `8a11` na nagłówek poprawki E3 `8a10` było **już
obecne w dostarczonym źródle v32.4.3**. v32.6 je zachowuje i testuje; nie
przedstawia tego jako nowej naprawy. Kod: `radio/pd10-wmt.c`, funkcje `patch`
i `initialize`. Dane odniesienia: vendor `wmt_ic_6620.c` i jego tablica rewizji.

## 2. Wi-Fi: rzeczywiste poprawki w v32.6

### Rezerwacja próby połączenia przed zmianą kluczy

Dotychczasowy port sprawdzał `PD10_IDLE` dopiero przed `wlanoidSetSsid`.
Wcześniejszy `wlanoidSetInfrastructureMode` czyści tablice kluczy, a callback
zdążył również zmienić tryb uwierzytelniania i szyfrowania. Powtórne żądanie
connect mogło więc uszkodzić istniejące połączenie, po czym zwrócić `EBUSY`.
Komentarz o czyszczeniu kluczy występuje w rzeczywistym vendorowym callbacku
`gl_cfg80211.c`; jego niezmienioną kopię zachowano w fixture testowym.

`network/mt6620/port.py:port_connect_lifecycle` teraz rezerwuje
`PD10_CONNECTING` przed pierwszym OID zmieniającym stan. Zajęte połączenie
kończy się `EBUSY` bez wywołania firmware. Błędy ustawienia infrastruktury,
autoryzacji, szyfrowania i celu połączenia kończą próbę i oddają stan do
`PD10_IDLE`; nie są już ignorowane. Zakończenie asocjacji, które nadejdzie
natychmiast, nie zostaje nadpisane stanem oczekiwania.

Callback sprawdza również długość SSID, BSSID, liczbę wybranych algorytmów,
nieobsługiwane typy uwierzytelniania i wymagane MFP. Przy podaniu obu wersji
WPA preferuje WPA2. Port pozostaje przeznaczony do STA i WPA/WPA2, bez WPA3
i bez deklarowania obsługi wymaganego PMF.

### SSID i BSSID są zachowane w jednym żądaniu JOIN

Vendorowy callback wybierał `SetSsid`, gdy SSID było niepuste, ignorując
równocześnie przekazany BSSID. Mogło to prowadzić do wyboru innego AP
o tej samej nazwie sieci.

Naprawa korzysta z istniejącego mechanizmu vendora:
`rConnSettings.fgIsConnByBssidIssued` oraz `aucBSSID`. Gdy cfg80211 poda
SSID i BSSID, port zapisuje ograniczenie BSSID i nadal wykonuje pojedynczy
`SetSsid`. Vendor `mgmt/scan.c:1896–1904` najpierw filtruje ten BSSID,
a jego polityka `CONNECT_BY_SSID_BEST_RSSI` w `:2090–2111` sprawdza SSID.
Następne żądanie bez BSSID usuwa ograniczenie. Sam BSSID bez SSID pozostaje
obsługiwany przez istniejący `SetBssid`. Nie dodano komendy firmware ani
dwóch konkurujących żądań JOIN.

### Właściwy backend WPA i brak kluczy w logu

`network/build-wifi.sh:23–27` wymaga statycznych bibliotek ARM libnl3
i buduje backend `nl80211`. Port natywny udostępnia cfg80211; ciche
zbudowanie obrazu tylko z WEXT dawałoby narzędzia niezdolne do sterowania
tym interfejsem. `network/wifi-service.sh:25–33` wybiera dla `phy80211`
właśnie `nl80211` i zgłasza brak backendu, jeśli obraz go nie zawiera.

Z `wlanoidSetAddKey` usunięto vendorowy blok `DBGLOG(... TRACE ...)`, który
wypisywał bajty zainstalowanych kluczy PTK/GTK. Pozostawiono informacje
o powodzeniu i błędach operacji. Zmiana jest wykonywana przez
`port_key_log_redaction` na przypiętej wersji `common/wlan_oid.c`.

DHCP uruchamia istniejący worker dopiero po stanie WPA `COMPLETED`.
Rozłączenie zatrzymuje jego własny proces i usuwa jego dzierżawę. Dostarczone
logi nie pozwalają stwierdzić, czy etap ten został choć raz osiągnięty na
nowym sterowniku. Test hosta sprawdza wybór backendu i obsługę dzierżawy;
nie emuluje udanego połączenia radiowego.

### Co sprawdzono i czego nie włączano na podstawie domysłu

Nie dodano `WMT FUNC_CTRL(WIFI,on)` przez analogię z Bluetooth. W przypiętym
vendorze `wmt_func_wifi_ctrl` używa `WMT_CTRL_SDIO_FUNC`, czyli ścieżki
rejestracji funkcji SDIO. BT używa innej ścieżki polecenia WMT. Rejestry HIF
porównano z `include/nic/mt6620_reg.h`; nie ma podstaw, aby dla uzyskania
pozornego wyniku zmieniać ich adresy lub deklarować obecność firmware.

W otrzymanym zestawie nie ma zidentyfikowanego pliku kalibracji WLAN NVRAM
z tej płyty. Zachowano opcjonalne `PD10_WIFI_NVRAM` i brak wysyłania
zerowej kalibracji. Trwałość i pochodzenie MAC pozostają do sprawdzenia:
vendor `wlanUpdateNetworkAddress` ma również ścieżkę generowania adresu,
więc poprawny składniowo MAC nie dowodzi odczytu fabrycznego NVRAM.

## 3. Bluetooth: ciągły transport zamiast jednorazowego Reset

Wcześniejsze `init-bt-test` włączało BT, sprawdzało zdarzenie HCI Reset
i wyłączało BT. Nie rejestrowało kontrolera Linux i nie mogło zapewniać
dalszego transportu poleceń, zdarzeń ani ACL/SCO.

v32.6 dodaje `radio/stp-runtime.h` oraz tryby:

```text
pd10-wmt serve UART firmware-dir ready-file
pd10-wmt serve-bt UART firmware-dir ready-file
```

`serve` utrzymuje wyłączną własność UART po inicjalizacji WMT. `serve-bt`
dodatkowo wymaga prawdziwego `/dev/vhci`, potwierdzonego WMT function-on
oraz rzeczywistej odpowiedzi MT6620 na HCI Reset. Dopiero wtedy tworzy
endpoint Linux HCI i przekazuje pakiety w obu kierunkach.

VHCI jest tu interfejsem transportowym jądra: Linux opisuje jego magistralę
jako wirtualną, ale odpowiedzi kontrolera pochodzą z UART MT6620. Program
nie tworzy zdarzeń udanego skanowania, adresu Bluetooth, odpowiedzi na
polecenia ani potwierdzeń sprzętowych. Używa udokumentowanego w źródle
Linux 5.19 rekordu tworzenia `[ff 00]` i jego czterobajtowej odpowiedzi.

### Własności transportu

- Zwykłe ramki STP sprawdzają checksum nagłówka i CRC16 payloadu. W locie
  pozostaje jeden payload TX. Brak ACK przez 1500 ms powoduje maksymalnie
  trzy retransmisje tej samej sekwencji i tych samych bajtów HCI, z aktualnym
  polem ACK. Przed retransmisją wysyłana jest vendorowa sekwencja `7f` × 4.
- Ponowiona ramka RX nie dociera do Linux drugi raz. Luka w sekwencji nie
  zostaje uznana za dostarczony pakiet. Obcy ACK, błąd CRC lub wyczerpanie
  retransmisji kończy usługę, zamiast tworzyć stan pozornego powodzenia.
- H4 jest składany także wtedy, gdy jeden pakiet HCI jest podzielony na
  kilka ramek STP albo jedna ramka zawiera kilka rekordów. Rozróżniane są
  kierunki Command/Event; obsługiwane są ACL i SCO. Nie deklaruje się ISO.
- FW_MSG typu 6/INFO ma osobną ścieżkę zgodną z vendorem: ignorowany byte
  checksum, dwa odrzucane bajty końcowe, brak udziału w ACK/seq. Zwykły
  firmware log nie może potwierdzić komendy ani przesunąć sekwencji RX.
  Logowane są tylko ograniczone liczbowo metadane. Typ 5/assert/reset
  kończy usługę z jednoznacznym błędem firmware.
- Jedna iteracja poll obsługuje także gotowy endpoint HCI po ramce INFO
  lub ACK. Strumień komunikatów UART nie blokuje bez potrzeby TX HCI.
- Brak `/dev/vhci` lub awaria samego endpointu HCI pozostawia działający
  serwis WMT/WLAN. Uszkodzenie wspólnego transportu UART jest błędem całej
  usługi; automatycznego odtwarzania radia w takiej sytuacji nie dodano.
- Usługa nie wysyła żądania SLEEP do wspólnego układu, gdy WLAN korzysta
  z aktywnego transportu. UART pozostaje na sprawdzanej wartości 115200.

Marker gotowości jest publikowany atomowo, z PID właściciela:

```text
WMT_READY v1 pid=123 hw=8a11 bluetooth=disabled
```

Pole `bluetooth` przyjmuje `disabled`, `unavailable`, `hci-pending` lub
`hciN`. Ostatnia wartość oznacza rejestrację endpointu Linux, nie ukończone
parowanie ani gotowość profilu audio. Usunięcie markera przy wyjściu jest
ograniczone do inode utworzonego przez ten proces. Kod wyjścia 1 oznacza
błąd transportu/protokołu; normalny SIGTERM/SIGINT kończy usługę kodem 0.
Jeżeli pozostał niepotwierdzony TX, właściciel radia musi wykonać cykl
zasilania przed ponowną inicjalizacją.

`PD10_BT_ENABLE=1` włącza wymagane `CONFIG_BT`, `BT_BREDR`, `BT_LE`
i `BT_HCIVHCI`; helper sprawdza te ustawienia po olddefconfig. Domyślna
wartość pozostaje 0. To przygotowanie rzeczywistego transportu HCI.
Nie dodano jeszcze kompletu BlueZ/D-Bus, interfejsu parowania, zarządzania
zaufanymi urządzeniami ani profili A2DP/HFP. Żadna z tych funkcji nie ma
potwierdzenia na PD10 w otrzymanych materiałach.

## 4. Weryfikacja wykonana na hoście

| Test | Wynik i granica |
| --- | --- |
| `radio/test-stp-runtime.py` | 12 scenariuszy PASS: rzeczywisty kod C, UART jako strumień i HCI jako rekordy; obustronne ramki, fragmentacja, ACL/SCO, wrap sekwencji, duplikaty, utracony ACK, NAK, CRC, limit retry, FW_MSG, odłączenie endpointu. |
| `radio/test-wmt.py` | 9 scenariuszy PTY PASS: E3/E4/E6, błędny chip/rewizja, odmowa patcha, CRC, praca ciągła, brak VHCI. INFO pojawia się również podczas transakcji inicjalizacji i nie zmienia sekwencji. |
| `network/mt6620/test-connect.py` | PASS na rzeczywistym vendorowym callbacku skompilowanym z modelem granicy OID: brak I/O przy EBUSY, propagacja błędów, ponawianie, WPA2, SSID+BSSID, natychmiastowe completion. Ten sam test odtwarza i odrzuca dawny błąd późnego EBUSY. |
| `network/test-network.py` | 6 scenariuszy PASS obejmujących backend i worker DHCP; bez testu radiowego. |
| `network/test-kconfig.py` | Helper i gate PASS, w tym BT=0/1 i odrzucenie nieprawidłowej wartości. Solver `conf` nieobecny na hoście: część używająca prawdziwego solvera SKIP. Obowiązkowy gate po target olddefconfig pozostaje w buildzie. |
| `network/mt6620/test-port.py` | Istniejące regresje portu PASS, w tym model własności i fixture wakeup. |

Nie wykonano tutaj pełnej nowej kompilacji ARM jądra i wszystkich plików
vendora ani testu na fizycznym PD10. Zmiany transformujące kod zostały
sprawdzone na przypiętych plikach źródłowych; granicy tej nie należy
zastępować deklaracją, że zbudowany obraz już działa.

## 5. Kryteria potwierdzenia na urządzeniu

Dla Wi-Fi potrzebny jest ciąg dowodów z jednego uruchomienia nowego obrazu:
WMT_READY po patchu E4/E3 → enumeracja `037a:020a` → aktywny natywny
`wlan`/`phy` → prawdziwe wyniki skanowania → WPA `COMPLETED` dla żądanego
BSSID → dzierżawa, trasa i DNS → rzeczywisty ruch IP. Ponowne połączenie
powinno działać bez restartowania radia i bez wyzerowania kluczy przez
drugie żądanie connect. Wynik samego `insmod` nie spełnia tych kryteriów.

Dla Bluetooth kolejność to: rzeczywisty HCI Reset → rejestracja `hciN`
→ poprawne odpowiedzi na odczyt wersji i adresu → skan → parowanie
z realnym urządzeniem, po dodaniu userspace BlueZ. Skan/parowanie powinny
zostać sprawdzone równocześnie z ruchem Wi-Fi, ponieważ obie funkcje
dzielą układ i część sekwencji zasilania.

## 6. Źródła pierwotne

Wszystkie pliki MediaTek odczytano z dokładnej rewizji
`ebc1b2bf704c79438b277c673d411fc6258be6a6`, używanej już przez ten port:

- [WMT: inicjalizacja MT6620 i rewizje patcha](https://github.com/MediaTek-Connectivity/mt6620/blob/ebc1b2bf704c79438b277c673d411fc6258be6a6/kernel/drivers/staging/mtk_wcn_combo/common/core/wmt_ic_6620.c).
- [WMT: sterowanie funkcjami Wi-Fi/BT](https://github.com/MediaTek-Connectivity/mt6620/blob/ebc1b2bf704c79438b277c673d411fc6258be6a6/kernel/drivers/staging/mtk_wcn_combo/common/core/wmt_func.c), szczególnie `wmt_func_wifi_ctrl` i `wmt_func_bt_on`.
- [STP: framing, ACK, retry, FW_MSG](https://github.com/MediaTek-Connectivity/mt6620/blob/ebc1b2bf704c79438b277c673d411fc6258be6a6/kernel/drivers/staging/mtk_wcn_combo/common/core/stp_core.c), szczególnie `:300–432`, `:770–796`, `:2067–2078`, `:2236–2420`.
- [cfg80211: oryginalny callback connect](https://github.com/MediaTek-Connectivity/mt6620/blob/ebc1b2bf704c79438b277c673d411fc6258be6a6/kernel/drivers/staging/mtk_wcn_combo/drv_wlan/mt6620/wlan/os/linux/gl_cfg80211.c).
- [OID: SSID/BSSID, klucze i szyfrowanie](https://github.com/MediaTek-Connectivity/mt6620/blob/ebc1b2bf704c79438b277c673d411fc6258be6a6/kernel/drivers/staging/mtk_wcn_combo/drv_wlan/mt6620/wlan/common/wlan_oid.c).
- [Scan: jednoczesne ograniczenie BSSID i SSID](https://github.com/MediaTek-Connectivity/mt6620/blob/ebc1b2bf704c79438b277c673d411fc6258be6a6/kernel/drivers/staging/mtk_wcn_combo/drv_wlan/mt6620/wlan/mgmt/scan.c).
- [HIF: mapa rejestrów](https://github.com/MediaTek-Connectivity/mt6620/blob/ebc1b2bf704c79438b277c673d411fc6258be6a6/kernel/drivers/staging/mtk_wcn_combo/drv_wlan/mt6620/wlan/include/nic/mt6620_reg.h).
- [Linux 5.19: VHCI, protokół tworzenia urządzenia i rekordy H4](https://github.com/torvalds/linux/blob/v5.19/drivers/bluetooth/hci_vhci.c).
