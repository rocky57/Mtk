# STATUS — Mesa na PD10

Baza tego wydania to 5dc96d3. W b472-adf927f tryb 4 z DOUTA zwrócił
fsc=000000 i fsu=000000. Tryb 3 z NO_LIT32 ponownie uzyskał fsc=1ae733
i fsu=00ff00. Mieszanie i gradient nadal nie przeszły. Nano Home
uruchomiło się z GPU_UI=0, DIRECT_KMS=0 i KMS_TEST=FAIL PHASE=BASIC.

Próby b459 i b461 korzystały z GLSL i zmieniały sposób dostarczania
bloków SA przez DOUTD. Późniejsze próby LIMM także sprawdzały wynik
shadera skompilowanego przez Mesę. W tej rewizji niewielki prostokąt
XR24 dostaje ręcznie zakodowany program fragmentu, a wynik jest
odczytywany z bufora przed eksportem KMS.

| Klatka | Program i oczekiwany piksel |
| --- | --- |
| control | LIMM do r0 i odczyt r0, d03080 |
| limm-a / limm-b | Zadanie wtórne zapisuje PA9 z SKIPINV i program główny czyta SA9, odpowiednio d03080 i 40b0e0 |
| noskip-a / noskip-b | To samo z wyłączonym SKIPINV w instrukcji zapisu, d03080 i 40b0e0 |

Po nieudanej klatce kontrolnej dalsze próby są pomijane. Gdy para
kolorów przejdzie, dany wariant potwierdzi odczyt SA9 po pojedynczym
zapisie i pozwoli wrócić do testów większego bloku SA. Jeżeli tylko
kontrola przejdzie, trzeba sprawdzić, czy wtórne zadanie zapisuje
do rejestru widocznego dla zadania głównego oraz czy jego alokacja i
uruchomienie są prawidłowe.

Po nieudanej kwalifikacji bazowej jedynym automatycznym kandydatem
jest tryb 3. Zmierzony odczyt SA9 nie zmienia warunków włączenia GPU
i nie modyfikuje renderowania interfejsu. Tryby 1, 2 i 4 pozostają
dostępne przez SGX_SA_MODE. Builder używa powervr_sgx z rewizji
7b957a3bd9cda71b58ea35d49986b8c60e7e9df7. Wersja obrazu
narzędziowego Mesy to 16.

Pakiet przeznaczony jest dla eMMC (BOOTIMG + SYSTEM). W home.txt
należy sprawdzić wiersze [mesa-gl] sa9 case=... oraz [sgx-sa9].
Start interfejsu i prezentację sprzętową nadal potwierdzają
GPU_UI=1, DIRECT_KMS=1 oraz rosnący licznik CONFIRMED w sgx-kms.txt.

## Zarejestrowane próby na PD10

| Build | Próba i wynik |
| --- | --- |
| b440-ece82ab, b441-a12915a | Clear, jednolity kolor i surowa tekstura przeszły. Zachowanie sprzętowych wartości DMS, USE i PDS po resecie nie naprawiło shaderów korzystających z SA. |
| b457-289f9e2 | Dodanie bitu LAST do słowa DOUTD w zadaniu SA zatrzymało 3D (rc=-11, irq=0). |
| b458-70069cf | Shader wykorzystujący tylko interpolowane vUv zwrócił 817e00 na XR24 i 847d00 na RG16. |
| b459-14899ea, b461-dc7333e | W macierzy DOUTD próbę z markerami w alfie powtórzono z markerami w czerwonym. W b461 baza, inna jednostka alokacji, pola kind/bit25 i przesunięcie adresu dst dały po 00ff00 zamiast oczekiwanych kolorów. |
| b462-78d4a53, b464-1458f8a | Próby USSE LIMM z kodami 0xfca00002 i 0xfca00003 dały fsc=ff00ff i fsu=00ff00. W źródłach ISA wariant 03 wskazuje adresowanie indeksowane, dlatego tej próby nie należy opisywać jako zapisu bezpośrednio do SA. |
| b464-1458f8a | Mesa smoke wykazał EGL/GBM, sprzętowy clear i odczyt RGB565. Próby TA/3D i kostka 1024×600 przeszły. W Nano Home przeszły clear, kolor bez mieszania i tekstura. GPU_UI=0, DIRECT_KMS=0. |
| b466-ba2e3c8 | Wcześniejsza macierz z PHAS/NOP, zmianą banku, p[1]=0 i rozmiarem PDS dała fsc=ff00ff we wszystkich próbach według planu w 6cebb60. |

Wyniki b464 pochodzą z logów mesa-probe.txt, sgx-ta.txt i home.txt.
Wcześniejsze wyniki zapisano w historii tego pliku oraz w PLAN_KROKU.md.
Tryby m1 i m2 z 0434b14 zmieniały jednocześnie HT_OBJ_CTL i zadanie
wtórne USSE/PDS, więc porównanie wymaga rozdzielenia parametrów.
Tryb m3 ustawiał SGX_DEBUG po inicjalizacji, podczas gdy kompilator czytał
SGX_COMPILER_DEBUG jednokrotnie. Obecny patch ustawia flagę NO_LIT32
wewnątrz kompilatora na podstawie aktywnego trybu.
