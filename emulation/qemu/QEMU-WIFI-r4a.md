# Wi-Fi r4a: wznowienie aktualizacji w Termuksie

Data: 2026-12-11. Dotyczy dostarczonego Update-Mtk-QEMU-WiFi-r4-Termux.sh.

## Potwierdzony błąd

W Termuksie model MT6620 zaliczył 15 grup. Następny zestaw zatrzymał się
przed uruchomieniem testów: Clang zgłosił unused-but-set-variable dla i
w przypiętym nicRxWaitResponse(). Skrypt zatrzymał się przed commitem i
pushem; przygotowane wcześniej źródła pozostały w katalogu roboczym.

Licznik jest zwiększany w pętli, lecz odczytywany tylko w DBGLOG. Makro
testowe usuwało całe wywołanie razem z argumentami. Błąd dotyczy warstwy
testowej i nie jest wynikiem próby fizycznego Wi-Fi ani bootowania QEMU.

## Poprawka

DBGLOG zachowuje wywołanie printf wewnątrz if (0). Kompilator widzi użyte
zmienne i sprawdza format. Wywołanie i argumenty nie są wykonywane.
Pozostają -Wall, -Wextra i -Werror. Przypięte ciała funkcji producenta,
manifest ich pochodzenia i produkcyjne poprawki ACK/RX pozostają bez zmian.

Nowa regresja sprawdza zmienną używaną wyłącznie w logu, brak wykonywania
efektów ubocznych argumentów oraz pusty stdout/stderr. Poprzednie makro
nie przechodzi tego testu także pod GCC.

Actions instaluje dodatkowo Clang i wymaga drugiego wykonania pełnego
zestawu vendor z HOSTCC=clang. To kontrola drugiej rodziny kompilatora na
Ubuntu, a nie emulacja Androida/Bionic. Nie zmieniono klucza cache QEMU,
przypiętych wersji, modeli ani obowiązkowych bootów ARM.

## Wykonana weryfikacja

- GCC 14.2: 16/16 testów vendor PASS, w tym 15 wcześniejszych regresji.
- GCC z ASAN i UBSAN: 16/16 PASS.
- Stare makro: nowa regresja kończy się błędem kompilacji.
- Nowe makro: regresja kompiluje się i nie wykonuje efektów ubocznych.
- Lokalny Clang, Android/Bionic, pełny nowy build QEMU i boot ARM nie
  zostały wykonane. Nowa bramka Clang musi przejść po pushu w Actions.

## Skrypt naprawczy

Fix-Mtk-QEMU-WiFi-r4a-Termux.sh zawiera pełny zestaw zmian r4 z poprawką.
Domyślnie wznawia zgłoszony katalog qemu-wifi-r4-1yda84uQ/repo, jeśli
istnieje; w przeciwnym razie pobiera świeży main do osobnego katalogu.
Opcja --resume /katalog/repo wskazuje inny przygotowany checkout.

Przed zapisem sprawdza wszystkie pliki względem zweryfikowanego main
683e2bcc, poprzedniego pakietu r4 lub końcowej poprawki. Zmiany użytkownika
powodują zatrzymanie przed zapisem. Wznowienie sprawdza gałąź main,
origin rocky57/Mtk i brak obcych plików w indeksie. Po testach dodaje tylko
pliki aktualizacji, tworzy commit i wykonuje zwykły HEAD:main push.
Konkurencyjnego commita na main nie nadpisuje.
Ponowne uruchomienie ponawia push także wtedy, gdy lokalny commit powstał
wcześniej, ale jego wysłanie zakończyło się błędem.

W Termuksie używa krótkiego TMPDIR w PREFIX/tmp dla socketów AF_UNIX oraz
sprawdza zależności, w tym nm z binutils. Zestaw wymaga Python >= 3.11.
Tryb --apply-only /katalog zmienia wyłącznie pliki lokalne.
