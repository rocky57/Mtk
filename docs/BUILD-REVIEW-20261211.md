# PD10 — przegląd buildów z 11 grudnia 2026

## Zakres i źródła

Przejrzano wszystkie 12 plików z dostarczonego `PD10-logs-4.zip`, następnie
wszystkie 10 plików `PD10-QEMU-logs-1.zip` oraz metadane etapów i artefaktów
trzech workflow GitHub Actions dla commita
`4e4e90ab27cbff554a0bb32a14c8d54547c9e0a7`.

Pierwszy ZIP zawiera logi budowania obrazu eMMC. Drugi zawiera logi
nieudanego qtest i kompilacji QEMU. Żaden nie jest logiem startu tabletu.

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

Najnowszy skrypt `Fix-Mtk-QEMU-r2-Termux.sh` zawiera również tę wcześniejszą,
sprawdzoną poprawkę runtime i poprzednie zmiany cache. Jeśli runtime r1
został już zastosowany, identyczne pliki są zachowywane bez ponownej zmiany.

## QEMU: potwierdzony błąd ABI i poprawka r2

W [jobie QEMU #1](https://github.com/rocky57/Mtk/actions/runs/48733418637/job/149807940538)
budowa emulatora zakończyła się linkowaniem, lecz z ostrzeżeniami
`implicit declaration of function get_system_memory` oraz konwersji `int`
na `MemoryRegion *`. Pełny log ujawnił brak nagłówka
`system/address-spaces.h` w `pd10.c`. Na 64-bitowym hoście wywołanie bez
prototypu gubi część wskaźnika przy pierwszym mapowaniu RAM, przed tworzeniem
CPU i pozostałych urządzeń. Następny krok qtest zgłosił reset połączenia
przy pierwszej operacji RAM; testy kart i boot nie zostały wykonane.

r2 dodaje właściwy nagłówek i flagi kompilatora traktujące brak deklaracji
oraz niezgodne konwersje wskaźników jako błędy. Dodaje także barierę QMP
przed pierwszą komendą qtest. [Pełna analiza błędu](../emulation/qemu/QEMU-CRASH-r2.md).

Potwierdzony problem workflow dotyczy cache: monolityczna akcja
[`actions/cache@v4`](https://github.com/actions/cache/blob/v4/action.yml)
ma krok zapisu wykonywany przy `success()`. Błąd qtest spowodował pominięcie
zapisu poprawnie skompilowanego emulatora i cache kompilatora.

Zachowane poprawki cache i diagnostyki:

- rozdziela restore i save, zapisując build QEMU przed qtest;
- zachowuje ccache po błędzie późniejszego testu, jeżeli job nie był anulowany;
- zachowuje dokładny klucz źródeł/builda QEMU zależny od kodu i wersji;
- uzupełnia diagnostykę wczesnego wyjścia emulatora, EOF i błędów protokołu;
- nadal publikuje binaria dopiero po przejściu qtest oraz kompletnego bootu.

Warunki zaliczenia testów urządzeń pozostają bez zmian. Poprawka nagłówka
usuwa potwierdzony błąd źródła, lecz pełny build i qtest r2 wymagają
ponownego wykonania Actions. Nie ma jeszcze potwierdzonego bootu Linuksa.

## Co nadal wymaga logu z urządzenia

Udane budowanie obrazu nie potwierdza odczytów i zapisów fizycznego eMMC/SD,
połączenia Wi-Fi, uruchomienia Bluetooth ani sprzętowego renderowania 3D.
W tym buildzie WLAN jest kompilowany; Bluetooth i natywne audio są wyłączone,
a końcowy log nadal wymienia brak SGX 3D. Zmiany częstotliwości czy bufora nie
rozstrzygną tych punktów bez śladu pierwszego błędu z tabletu.

Następne rozstrzygające wyniki to qtest i boot po poprawce QEMU r2 oraz log
USB/UART tabletu z obrazem zawierającym poprawkę runtime v32.6-r1.
