# PD10 SGX531 b161

Cel sprzętowy to ID 0x01160000, rev 0x00010100. Operacja FRAME używa tej samej
kontroli ID, zegarów i resetu co potwierdzone trójkąty b159. Nie wymaga b160.
Każdy obraz powstaje w pojedynczym przebiegu ISP na buforze GEM. Powierzchnia
wyjściowa zawiera 608 wierszy i stronę kontrolną, przycięcie PBE kończy się
na wierszu 599. Dwa wyjścia są używane naprzemiennie. To nie jest page flip LCD.

## Źródła

Oryginalny drivers/system_vendor_lib/libsrv_um.so, ARM little endian,
SHA256 91ff200d3e910a08cc5a90f781b08d76c077ff7ad5bf4b0160ab792a35d552d6.
Offsety pliku można sprawdzić przez arm-linux-gnueabihf-objdump -d oraz od -tx4.

- 0x1c3f8–0x1c428 wylicza ostatni kafel z dzieleniem przez 16, X w starszej połowie.
- 0x1da30–34 i 0x1db44–58 zapisują pitch / 2 - 1 dla parzystej szerokości.
- 0x1dad0–0x1db04 pakuje końce obszaru minus jeden z przesunięciem Y o 12.
- 0x14564–0x1459c wywołuje procedurę tekstury 0x1dbf4, zapisuje 0xf800
  i ustawia bit 20. 0x1dc48–50 dodaje bity T0, 0x1dd4c–88 koduje
  wymiary i adres. 0x1d4ac–0x1d4fc zapisuje słowa 0,1,2,4,8,9,3.
  Szablon PDS 0x22450, instrukcja mieszania 0x21dbc.
- Powervr_sgx ec4f94e, docs/ISA.md, tools/tex/sgxtex.c i sgx_frame.c
  służą do porównania pól instrukcji. Program mieszania zmienia bank
  źródła z pa0 na r0. Dobór słów zadania, orientacja UV i praca TAG
  w ścieżce bez mikrokernela nadal wymagają sprawdzenia na PD10.

## Działanie

Po trójkątach b159 startują programy --stage8, --blend, --texture.
Awaria sprzętowa, przekroczenie czasu lub naruszenie granic blokują dalsze
zlecenia. Niezgodność samych kolorów pozwala na kolejną niezależną próbę.
Test sprawdza przerwanie, zawartość RGB i obszar kontrolny. Tekstura to
BGRA8888 1:1, blending dotyczy jednolitego koloru nad tłem.

Po zatwierdzeniu pełnej klatki nano-home uruchamia w tle maksymalnie raz
na minutę rysowanie pulpitu w trybie Aurora bez zdjęcia. Jeżeli sampler
zadziałał, drugi przebieg czyta pierwszy GEM jako teksturę. Przy awarii
aplikacja wyłącza kolejne próby. NANO_CPU_ONLY wyłącza użycie tła w UI.
Napisy, panele, konwersja do RGB565 i prezentacja przez fb0 pozostają na CPU.
Dotychczasowe raporty sgx-stage7.txt, sgx-stage8.txt, sgx-stage9.txt i
sgx-summary.txt rozróżniają te ścieżki. Nie wprowadzono nowych nazw w SMB.
