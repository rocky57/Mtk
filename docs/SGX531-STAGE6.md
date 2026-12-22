# Eksperymentalny test SGX531 Stage 6 w Recovery

Test uruchamia sprzętowe czyszczenie bufora i cztery klatki z trójkątem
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
`STAGE6_RENDER_TEST=PASS`, `STAGE6_EXIT=0` i `BAD_PIXELS=0` dla każdej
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
