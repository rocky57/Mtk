# STATUS — Mesa na PD10

Build `b476-3719c67` zakończył kontrolę SA9 błędem submitu
`rc=-5 irq=0 bif=0000c400/0e904000`. Odczytany piksel `e82020`
pochodził z obszaru poprzedniego testu. `nolit32` dał oczekiwany
`fsc=1ae733`. `fsu`, mieszanie i gradient nadal nie przeszły.
KMS zapisał `PHASE=BASIC`, `QUEUED=0`, `CONFIRMED=0`.

Nowa próba używa jednego kwadratu 16 × 16. Kontrola generuje
`d03080` w głównym programie USSE. Próby DOUTD czytają cztery
słowa z bufora parametrów klatki do `sa9–sa12` i składają z nich
kolor. Słowo `0x00600903` odpowiada blokowi czterech słów
w generatorze stockowego `libGLESv2_mtk.so` pod offsetem ELF
`0x30650`. Zadanie wtórne uruchamia istniejący program nop.

W `home.txt` szukaj trzech wierszy `[mesa-gl] sa9`:
`control=d03080`, `doutd-a=b06090`, `doutd-b=40b0e0`.
Każdy wynik PASS wymaga poprawnego piksela, `submitted=1`,
`rc=0`, niezerowego IRQ i czystego BIF. Po błędzie submitu
dalsze próby w tym zestawie są pomijane. Pełne UI nadal przechodzi
dotychczasową kwalifikację renderowania i prezentacji.

Wersja obrazu narzędziowego Mesy to 18. Istniejący eksport SMB
przekazuje `home.txt`, `mesa-probe.txt`, `sgx-nano-home.txt`
oraz `sgx-kms.txt`. Weryfikacja sprzętowa po zbudowaniu obrazu
eMMC z `PD10_MESA_STACK=1` pozostaje do wykonania.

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
