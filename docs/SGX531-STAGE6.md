# Eksperymentalny test SGX531 Stage 6 w Recovery

Test uruchamia sprzętowe czyszczenie bufora i cztery klatki z trójkątem
na SGX531 o ID `01160000` i rewizji `00010100`. Sterownik przygotowuje
bufor parametrów i listy kafli na CPU. ISP/TSP rasteryzują i cieniują
trójkąt, a PBE zapisuje BGRA8888 do bufora GEM. Test czeka na przerwanie
końca renderowania i sprawdza piksele z odczytu GEM. Tryb testowy nie
uruchamia VDM/TA i nie wprowadza EGL/GLES.

Moduł i `pd10-sgx-test` muszą pochodzić z tego samego buildu Recovery
z włączonym SGX. Po starcie Recovery uruchom z jego powłoki:

```sh
/bin/pd10-sgx-test
output=$(/bin/busybox mktemp -d /run/pd10/sgx-stage6.XXXXXX)
/bin/pd10-sgx-test --stage6 "$output" > "$output/result.txt" 2>&1
cat "$output/result.txt"
```

Pierwsze wywołanie sprawdza dotychczasową ścieżkę USSE. Test 3D jest
ręczny i nie wchodzi do sekwencji startowej Nano Home. Na koniec szukaj
`STAGE6_RENDER_TEST=PASS`, `PBE_IRQ=1` i `BAD_PIXELS=0` dla każdej
klatki. Przy błędzie zachowaj `result.txt` i komunikaty `Stage 6` z
`dmesg`. Kody błędów pozwalają odróżnić brak przerwania od błędu BIF.

Katalog wyników zawiera `clear.rgb565` i `triangle-0000.rgb565` do
`triangle-0003.rgb565`. Każdy plik ma 8192 bajty. Konwersja do RGB565
dotyczy tylko zrzutów. Walidator w programie sprawdza oryginalne kanały
koloru z bufora GEM z pominięciem konwencji wypełnienia ukośnej
krawędzi. Przy każdym uruchomieniu użyj nowego katalogu wyników.

Format bufora parametrów, programy PDS i słowa PBE są oparte na
[eksperymencie z SGX530](https://github.com/The1TrueJoe/powervr_sgx/blob/ec4f94e7770d099fea65b79c906449dc98f112b5/docs/log/entries/2026-11-29-2345-sgx530-host-triangle-every-tile.md).
Zgodność sekwencji z SGX531 wymaga uruchomienia na PD10.
