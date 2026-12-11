# PD10 — przegląd buildów z 11 grudnia 2026

## Zakres i źródła

Przejrzano wszystkie 12 plików z dostarczonego `PD10-logs-4.zip` oraz
metadane etapów i artefaktów trzech workflow GitHub Actions dla commita
`4e4e90ab27cbff554a0bb32a14c8d54547c9e0a7`.

ZIP zawiera logi budowania obrazu eMMC. Nie zawiera logu startu tabletu
ani logów nieudanego qtest.

| Workflow | Wynik i zakres potwierdzenia |
|---|---|
| [PD10 eMMC #4](https://github.com/rocky57/Mtk/actions/runs/48733418740) | PASS: budowa i walidacja pary BOOTIMG + SYSTEM |
| [PD10 Recovery #4](https://github.com/rocky57/Mtk/actions/runs/48733418743) | PASS według statusu Actions; pełnych logów tego workflow nie było w przesłanym ZIP-ie |
| [PD10 QEMU laboratory #1](https://github.com/rocky57/Mtk/actions/runs/48733418637) | Kompilacja QEMU PASS; krok qtest FAIL; build laboratoryjnego kernela i boot pominięte |

## Co potwierdza dostarczony ZIP

W `logs/v32.6-build.log` końcowy komunikat to:

> PASS: v32.6 image pair; no tablet hardware test. Keep original Recovery.

Parametry końcowej pary obrazów:

| Element | Rozmiar |
|---|---:|
| BOOTIMG | 4 083 712 B |
| Limit BOOTIMG | 6 291 456 B |
| Zapas w BOOTIMG | 2 207 744 B |
| SquashFS | 4 608 000 B |
| Region na niezmienny SYSTEM | 134 217 728 B |
| Obszar scratch | 1 048 576 B |
| Obszar stanu ext4 | 401 604 608 B |
| Pełny surowy SYSTEM | 536 870 912 B |

Komunikat wspólnego pakera `Recovery=4083712/...` występuje również przy
budowaniu BOOTIMG. Nie jest to pomiar obrazu z osobnego workflow Recovery #4.

`base/work/build.log` potwierdza wybór prawidłowego BusyBox: statyczny ELF32
ARM, 1 284 688 B, SHA-256
`9b89dbebc390b4b9174a449df18b422892387bf35717a63cf1e0aef5b4e8dcfe`.
Poprzedni błąd `Failed to read file header` nie występuje w tym buildzie.

Build korzystał z cache źródeł WLAN, drzewa kernela i programów pomocniczych.
Wpisy `CACHE MISS` w `self-test.log` obejmują celowe testy unieważniania cache;
nie oznaczają same w sobie awarii cache produkcyjnego.

Ostrzeżenie APT o pobraniu pakietu przez root oraz ostrzeżenia DTC/linkera
nie przerwały tego builda. Starsze numery wersji w nazwach pośrednich logów
pochodzą z kolejnych warstw bazowego buildera; końcowa walidacja dotyczy v32.6.

## Zmiana runtime v32.6-r1 nie została jeszcze opublikowana

Sprawdzony commit dodał katalog QEMU i jego workflow. Jego rodzicem jest
`c2aca42554f3632697e818c4b75398c2c66b8ff9`, a zmiany nie obejmują sterowników
runtime ani wrappera buildu. W sprawdzonym `current/payload/network/mt6620/port.py`
nie ma poprawki `nic/nic_tx.c` inicjalizującej wskaźnik TX. Wrapper nie uruchamia
testów `test-tx-buffer.py` i `test-failure-snapshot.py`.

Zielony build #4 nie zawiera więc wcześniejszej poprawki dostarczonej jako
`Fix-Mtk-v32.6-r1-Termux.sh`. Nie jest to dowód, że cache pominął tę zmianę:
nie ma jej jeszcze w sprawdzonych źródłach na GitHub. Po jej zastosowaniu
nowy log runtime powinien zawierać `RUNTIME_REVISION=v32.6-r1`.

Skrypt `Update-Mtk-v32.6-r1-QEMU-CI-Termux.sh` łączy tę wcześniejszą,
sprawdzoną poprawkę runtime z opisaną niżej zmianą CI. Jeśli runtime r1
został już zastosowany, identyczne pliki są zachowywane bez ponownej zmiany.

## QEMU: potwierdzone ograniczenie i poprawka CI

W [jobie QEMU #1](https://github.com/rocky57/Mtk/actions/runs/48733418637/job/149807940538)
budowa emulatora zakończyła się powodzeniem. Następny krok, testy urządzeń
przez qtest, zakończył się błędem. Sam status kroku i jego czas nie pozwalają
rozstrzygnąć, czy zawiodła inicjalizacja maszyny, dostęp MMIO czy późniejsza
asercja. Potrzebny jest artefakt `PD10-QEMU-logs-1` z tego uruchomienia.

Potwierdzony problem workflow dotyczy cache: monolityczna akcja
[`actions/cache@v4`](https://github.com/actions/cache/blob/v4/action.yml)
ma krok zapisu wykonywany przy `success()`. Błąd qtest spowodował pominięcie
zapisu poprawnie skompilowanego emulatora i cache kompilatora.

Przygotowana poprawka:

- rozdziela restore i save, zapisując build QEMU przed qtest;
- zachowuje ccache po błędzie późniejszego testu, jeżeli job nie był anulowany;
- zachowuje dokładny klucz źródeł/builda QEMU zależny od kodu i wersji;
- uzupełnia diagnostykę wczesnego wyjścia emulatora, EOF i błędów protokołu;
- nadal publikuje binaria dopiero po przejściu qtest oraz kompletnego bootu.

Nie zmieniono modeli C ani warunków zaliczenia testów urządzeń. Poprawka CI
nie jest potwierdzeniem usunięcia nieustalonej przyczyny błędu qtest.

## Co nadal wymaga logu z urządzenia

Udane budowanie obrazu nie potwierdza odczytów i zapisów fizycznego eMMC/SD,
połączenia Wi-Fi, uruchomienia Bluetooth ani sprzętowego renderowania 3D.
W tym buildzie WLAN jest kompilowany; Bluetooth i natywne audio są wyłączone,
a końcowy log nadal wymienia brak SGX 3D. Zmiany częstotliwości czy bufora nie
rozstrzygną tych punktów bez śladu pierwszego błędu z tabletu.

Następne rozstrzygające materiały to log QEMU z właściwego artefaktu oraz log
USB/UART tabletu z obrazem zawierającym poprawkę runtime v32.6-r1.
