# Eksperymentalny test SGX531 Stage 6 w Recovery

Test uruchamia sprzętowe czyszczenie bufora i 32 klatki z trójkątem
na SGX531 o ID `01160000` i rewizji `00010100`. Sterownik przygotowuje
bufor parametrów i listy kafli na CPU. ISP/TSP rasteryzują i cieniują
trójkąt, a PBE zapisuje BGRA8888 do bufora GEM. Test czeka na przerwanie
końca renderowania i sprawdza piksele z odczytu GEM. Tryb testowy nie
uruchamia VDM/TA i nie wprowadza EGL/GLES.

Moduł i `pd10-sgx-test` muszą pochodzić z tego samego buildu Recovery
z włączonym SGX. Włóż kartę SD, uruchom Recovery i odłącz USB, jak przy
pozostałych eksportach diagnostycznych. Po starcie Nano Home worker sam
uruchomi test i zapisze raport w `PD10-Logs/boot-*/sgx-stage6.txt` na SD.
`sgx-probe.txt` nadal zawiera wynik testu USSE. W raporcie Stage 6 szukaj
`STAGE6_RENDER_TEST=PASS`, `STAGE6_EXIT=0`, `TRIANGLES_OK=32/32` i `BAD_PIXELS=0` dla każdej
klatki. Przy błędzie raport zawiera kod zakończenia i komunikaty sterownika.

`Stage 6 cache pre-kick` zawiera surowy stan cache przed i po
unieważnieniu oraz bit zakończenia MADD. Maska `0x45` pochodzi z SGX530.
Jej niepełne pokrycie na SGX531 jest obserwacją i nie zatrzymuje próby
3D.

Gdy pierwsze czyszczenie zwróci timeout, a bufor pozostanie zerowy,
program wykona jedną dodatkową próbę. Jej program końca kafla zapisuje
`53475845` do prywatnego bufora diagnostycznego przed poleceniami PBE.
`EOT_MARKER ... SEEN=1` potwierdza wykonanie tego zapisu przez USSE.
`SEEN=0` oznacza brak zaobserwowanego zapisu. Raport zachowuje wynik
pierwszego czyszczenia i kończy się `FAIL` także wtedy, gdy próba
diagnostyczna powiedzie się.

Jeśli próba końca kafla także przekroczy limit, test uruchomi krótki
program PDS pomijający selekcję zdarzenia. `PIXEL_EVENT_MARKER … SEEN=1`
dowodzi, że program zdarzeń pikselowych uruchomił USSE i wykonał zapis.
Ta próba nie emituje danych do PBE. Timeout tej próby bez przerwania
PBE jest oczekiwany, a jej wynik odczytuje się ze znacznika.

Ręczne uruchomienie z zapisem zrzutów w RAM pozostaje dostępne:
```sh
output=$(/bin/busybox mktemp -d /run/pd10/sgx-stage6.XXXXXX)
/bin/pd10-sgx-test --stage6 "$output"
```

Katalog wyników zawiera `clear.rgb565` i `triangle-0000.rgb565` do
`triangle-0003.rgb565`. Każdy plik ma 8192 bajty. Konwersja do RGB565
dotyczy tylko zrzutów. Walidator w programie sprawdza oryginalne kanały
koloru z bufora GEM z pominięciem konwencji wypełnienia ukośnej
krawędzi. Przy każdym uruchomieniu użyj nowego katalogu wyników.

Format bufora parametrów, programy PDS i słowa PBE są oparte na
[eksperymencie z SGX530](https://github.com/The1TrueJoe/powervr_sgx/blob/ec4f94e7770d099fea65b79c906449dc98f112b5/docs/log/entries/2026-11-29-2345-sgx530-host-triangle-every-tile.md).
Zgodność sekwencji z SGX531 wymaga uruchomienia na PD10.

## b150 — diagnostyka po błędzie kafelka

Scena 10 pozostaje kontrolą. Po timeout lub błędnym kolorze test wykonuje
kolejno 11 (skasowanie TRIG_3D przed startem), 12 (próbkowanie ISP_END_TILE),
13 (oryginalny routing PDS), 14 (emisja bez znacznika) i 15 (powtórka 10).
Błąd I/O lub zmiana poza kafelkiem zatrzymuje dodatkowe próby. Sukces
próby diagnostycznej nie zmienia pierwotnego FAIL. ISP_TILE=0 oznacza
brak zaobserwowanego bitu. Scena 12 próbkuje go także w pętli oczekiwania.
USEC_BYP pokazuje bit 8 rejestru 0xD00 według MNE BRN34028 z OpenPVRSGX.
Nazwy EVENT_KICK2 i EVENT_TIMER odpowiadają sgx531defs.h. Adresy bez zmian.

Przy włączonej Sambie lokalny plik z samym STARTED jest pomijany.
Raport sgx-stage6.txt z końcowym STAGE6_REPORT=COMPLETE trafia do
katalogu bieżącego startu przy kolejnej synchronizacji, również po FAIL.
COMPLETE oznacza zakończenie zbierania danych. Wynik GPU podaje STAGE6_RENDER_TEST.

## b152 — rozpoznanie wejść zdarzenia pikselowego

Po nieudanej powtórce 15 test uruchamia próby bez emisji. Oczekiwany
timeout tych prób nie oznacza poprawnego renderowania. Wynik pierwotnego
testu pozostaje FAIL. Błąd BIF, niespodziewane IRQ albo błąd ioctl inny
niż timeout zatrzymuje sekwencję. Limit procesu w init wynosi 12 s.

- 19 sprawdza cztery ścieżki DOUTU na stałym bicie 25 słowa DS0[0].
  HITS to maska czterech znaczników w prywatnym buforze. Oczekujemy 1,2,4,8.
- 16 i 17 po udanej kalibracji próbkują IN0 oraz IN1 po dwa bity na start.
  KNOWN oznacza pary z dokładnie jednym znacznikiem. ESTIMATE składa dane
  z 16 oddzielnych uruchomień. Nie jest to atomowy odczyt rejestru.
  Kodowanie wejść oparto na tools/tex/sgxtex.c z The1TrueJoe/powervr_sgx.
  Kalibracja sprawdza selekcję ścieżek, a identyfikacja IN0/IN1 na SGX531
  pozostaje hipotezą do weryfikacji.
- 18 porównuje bity 2 i 8 IN1. Także po błędzie kalibracji osobne próby
  SET i CLEAR korzystają z pojedynczego celu DOUTU. Dwa identyczne wyniki
  SEEN nie rozstrzygają stanu bitu.
- 20 testuje znacznik z trzecim operandem sceny 10 bez EMITPIX.
  21 zapisuje dane przygotowanego PB i stan ISP dla trybu clear (RGN=0).
  22 powtarza scenę 10 tylko po poprawnych kontrolach 19–21.

Rozmiar ioctl jest stały. W scenach 16–21 reserved[0] wybiera parę lub
wariant (16/17: 0–15, 18: 0–4, 19: 0–3, pozostałe: 0). reserved[1] musi
być zerowe na wejściu i zwraca maskę znaczników. Pozostałe sceny wymagają
obu zer. Używaj programu i modułu z jednego buildu. Raport sgx-stage6.txt
jest nadal eksportowany przez SMB po zakończeniu zbierania danych.

## b154 — rozmieszczenie danych PDS na PD10

Stage 6 układa cztery wiersze po DS0[2i], DS0[2i+1], DS1[2i], DS1[2i+1].
Zmiana obejmuje renderowanie i dotychczasowe próby. Kod zaczyna się nadal
od słowa 16. Trzeci operand stałego kafelka trafia do słowa 2. Adres GEM,
instrukcje emisji i rozmiar ioctl pozostają bez zmian.

Hipoteza wynika z b153-dcb7ce5. W modelu dwusłowowym stary układ czyta
maski ze słów 6 i 7 (0x02003c00 i 0). Wybiera parę nr 1, czyli słowo 4
z adresem programu nr 2. Daje to HITS=4 dla wszystkich czterech prób.
Po przepakowaniu model przewiduje HITS=1,2,4,8. Test hosta sprawdza oba
przypadki. Układ wymaga potwierdzenia na SGX531 rev 110.

Sprawdź BUILD_TAG i STAGE6_REPORT=COMPLETE w sgx-stage6.txt na SMB.
Jeżeli scena 10 działa, próby awaryjne wraz z kalibracją mogą się nie
uruchomić. Wymagaj MATCH=256/256, OUTSIDE_CHANGED=0, IRQ zakończenia,
poprawnego clear i czterech klatek oraz STAGE6_RENDER_TEST=PASS.
Sama kalibracja nie potwierdza renderowania.

### b156 — SGX531, renderowanie bez mikrokernela

W b155 poprawne piksele i IRQ współistniały z błędem BIF. W Stage 6
pozostawiamy wyłączone zdarzenia EDM (0xa58) od początku konfiguracji.
Zachowujemy zdarzenia pikseli i przerwanie hosta PBE. Stage 5 zachowuje
własną konfigurację. To hipoteza do weryfikacji na PD10. Adres 0xa58
wynika z analizy libsrv_init.so. Dekodowanie BIF oparto na źródłach
Demeterp/w732_kernel_src 7fc283d1, services4/srvkm/hwdefs/sgx531defs.h
oraz devices/sgx/sgxinit.c i sgxreset.c.

Jeśli po unieważnieniu MMU nadal trwają odczyty, pomijamy start i resetujemy
GPU. Błąd BIF pozostaje błędem nawet przy komplecie pikseli. Pierwszą próbkę
zbieramy także w IRQ przed potwierdzeniem zdarzenia. W raporcie sprawdź
etap, adres wirtualny GPU, zgodność katalogu i stan PDE/PTE. Nie dodajemy
mapowań na podstawie samego adresu błędu.

W sgx-stage6.txt na Sambie oczekujemy STAGE6_SUMMARY CLEAR_OK=1 TRIANGLES_OK=4/4 TILE=PASS
oraz STAGE6_RENDER_TEST=PASS i STAGE6_REPORT=COMPLETE dla tego samego uruchomienia.

## Test EGL/GLES 2.0 z SD

Po zainstalowaniu stosu ARMv7 z backendem SGX531 zbuduj test z nagłówkami
EGL/GLES2 tego stosu:

```sh
arm-linux-gnueabihf-gcc -std=c99 -O2 -Wall -Wextra -Werror   current/payload/gpu/pd10-egl-smoke.c -o pd10-egl-smoke -lEGL -lGLESv2
```

Skopiuj binarkę i biblioteki runtime do katalogu testowego na SD. W
środowisku ARMv7, które może wykonywać pliki z tego katalogu, uruchom:

```sh
EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=false LD_LIBRARY_PATH="$PWD/lib"   ./pd10-egl-smoke > sgx-egl.txt 2>&1
```

Do odbioru potrzebne są `GL_RENDERER` z SGX531, `EGL_PIXEL_TEST=PASS`,
32 wpisy `EGL_FRAME` bez błędów oraz odpowiadające im zgłoszenia zakończenia
zadań w logu sterownika. Sam renderer i porównanie pikseli nie potwierdzają
wykonania zadań przez SGX. Test korzysta ze stosu dostarczonego przez system.
