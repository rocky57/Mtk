# QEMU r2 — błąd wskaźnika przy inicjalizacji pamięci

Materiał: wszystkie 10 plików `PD10-QEMU-logs-1.zip`, workflow
[PD10 QEMU laboratory #1](https://github.com/rocky57/Mtk/actions/runs/48733418637),
commit `4e4e90ab27cbff554a0bb32a14c8d54547c9e0a7`.

## Potwierdzony błąd źródła

`qemu-build.log`, wiersze 1790–1802, zawiera:

```text
warning: implicit declaration of function ‘get_system_memory’
warning: passing argument 1 of ‘memory_region_add_subregion’ makes pointer from integer without a cast
note: expected ‘MemoryRegion *’ but argument is of type ‘int’
```

Build używa GCC 13.3, hosta x86_64 i flagi `-m64`.
Wywołanie znajduje się w `pd10_init()` przed utworzeniem CPU i urządzeń:

```c
memory_region_add_subregion(get_system_memory(), PD10_RAM_BASE, ms->ram);
```

Bez deklaracji wynik funkcji potraktowano jak `int`. Tymczasem rzeczywista
funkcja zwraca wskaźnik. Na tym ABI prowadzi to do utraty górnej części
64-bitowego adresu przed przekazaniem go do funkcji mapującej pamięć.

Właściwy prototyp pochodzi z przypiętego QEMU 10.1:
[`include/system/address-spaces.h`](https://github.com/qemu/qemu/blob/v10.1.0/include/system/address-spaces.h),
blob `72d17afb0ff1be414249b618a276d26ca64ea538`:

```c
MemoryRegion *get_system_memory(void);
```

**Naprawa:** dodano `#include "system/address-spaces.h"` w `pd10.c`.
Nie zmieniono adresu RAM, modelu CPU, rejestrów MSDC ani protokołu kart.

## Dlaczego build wyglądał na udany

Poprzednia konfiguracja dopuszczała ostrzeżenia (`werror: false`). Linker
znajdował symbol funkcji, więc plik wykonywalny powstawał mimo błędnego ABI
w miejscu wywołania. `-machine help` potwierdzał obecność zarejestrowanego
typu maszyny; nie uruchamiał funkcji `pd10_init()`.

Testy C GPT/SYSIRQ i MSDC nie kompilują funkcji inicjalizującej płytę.
Ich PASS nie obejmował zatem tego wywołania.

Build r2 dodaje do rzeczywistych flag kompilatora:

```text
-Werror=implicit-function-declaration
-Werror=int-conversion
-Werror=incompatible-pointer-types
```

Wadliwy wariant musi teraz zakończyć build błędem przed etapem qtest.
Pozostałe ostrzeżenia zachowują politykę release QEMU.

## Co pokazuje traceback klienta

Pierwszy test zatrzymał się na `writel 0x01601000 0xa57a1234`, czekając na
odpowiedź: `ConnectionResetError: [Errno 104] Connection reset by peer`.
`qtest/none.log` ma zero bajtów. Nie wykonano testów kart ani bootu Linuksa.

QEMU tworzy backend qtest przed `qemu_init_board()`: zobacz
[`system/vl.c`](https://github.com/qemu/qemu/blob/v10.1.0/system/vl.c),
`qemu_create_late_backends()` i `qmp_x_exit_preconfig()`.
Połączenie mogło więc już istnieć, gdy funkcja płyty dostała uszkodzony
wskaźnik. Sam traceback klienta nie dowodzi wykonania zapisu RAM przez QEMU.

Błąd deklaracji jest bezpośrednio wykazany. Związek z zerwaniem połączenia
jest silny i zgodny z kolejnością inicjalizacji, ale pierwszy runner nie
zachował kodu wyjścia ani backtrace procesu. Nie przypisujemy temu konkretnemu
uruchomieniu nieudokumentowanego numeru sygnału.

## Bariera gotowości i diagnostyka

r2 dodaje osobne połączenie QMP i czeka na greeting, odpowiedź
`qmp_capabilities` oraz `query-status`, zanim wyśle jakąkolwiek komendę qtest.
To poprawa synchronizacji zgodna ze sposobem inicjalizacji
[`tests/qtest/libqtest.c`](https://github.com/qemu/qemu/blob/v10.1.0/tests/qtest/libqtest.c).
Samo greeting powstaje przy otwarciu kanału i nie jest wystarczającą barierą.

Odpowiedzi są dopasowywane przez ID; zdarzenia QMP nie zastępują odpowiedzi
na komendę. Obowiązuje ograniczony czas startu. EOF, timeout i błąd QMP/qtest
kończą test błędem, z zachowaniem polecenia, statusu procesu i jego logu.

Pozostają wcześniejsze poprawki: pełny argv i log w katalogu wyników,
jawne `error` w JSON oraz zapis cache QEMU przed testami i ccache po ich
niepowodzeniu. Binariów laboratorium nie publikuje się przed pełnym PASS.

## Weryfikacja i jej granice

Izolowany test hostowy odtworzył ten sam mechanizm ABI na dwóch plikach C:
caller bez prototypu skompilował się z ostrzeżeniami, a użycie uszkodzonego
wskaźnika zakończyło się błędem ASAN. Wariant z prototypem przeszedł.
Wadliwy caller z trzema wskazanymi flagami został odrzucony przy kompilacji.
Jest to dowód mechanizmu; nie jest to lokalne wykonanie pełnego QEMU.

Pełne źródła i zależności QEMU nie są dostępne w środowisku przygotowania,
a tworzenie gniazd Unix jest tutaj blokowane. Dlatego pełny build r2,
rzeczywisty qtest i boot laboratoryjnego kernela wymagają uruchomienia
workflow. Wynik poprawki pozostaje niepotwierdzony w tych trzech etapach.

Testy SD/eMMC zachowują swoje wymagania. Nie ma obejścia błędu przez
wyłączenie asercji, fikcyjne odpowiedzi MMIO lub zmianę parametrów kart.
