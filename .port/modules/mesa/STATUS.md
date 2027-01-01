# STATUS — Mesa na PD10

Build `b479-b1f7c08` zaliczył kontrolę `d03080`. Sekwencja OR na
rejestrach tymczasowych dała `f83080` i `fe6fec`. Wszystkie próby
odczytu SA9, z LIMM oraz DOUTD bez i z bitem 25, zwróciły `4760ac`
przy poprawnym IRQ i BIF. Nano Home wybrało `CPU_SAFE`.

W nowej macierzy `home.txt` zawiera wpisy `[mesa-gl] sa9`:
- `control` zachowuje działający kwadrat i oczekuje `d03080`.
- `r0-a/b`, `r1-a/b`, `r2-a/b` i `r5-a/b` wykonują jeden
  LIMM i jedno OR do o0. Te osiem prób ma tę samą alokację sześciu
  rejestrów tymczasowych i oczekuje naprzemiennie `b06090`, `40b0e0`.
- Pary `limm-a/b`, `doutd-a/b` i `doutd-b25-a/b` zachowują
  bezpośredni odczyt SA9 i te same dwie wartości kontrolne.

Każdy PASS wymaga oczekiwanego koloru, `rc=0`, IRQ i czystego BIF.
W razie błędu submitu pozostałe próby są pomijane. Sam wynik macierzy
nie zastępuje testu uniformów, mieszania, gradientu ani prezentacji KMS.

Wersja obrazu narzędziowego Mesy to 20. Logi `home.txt`,
`mesa-probe.txt`, `sgx-nano-home.txt` i `sgx-kms.txt` są
w istniejącym eksporcie SMB.

## Szybki test przez GitHub OTA

Workflow **PD10 Mesa SGX531 GitHub OTA** uruchamia się po pushu na
`pd10/mesa-hot-ota/*`. Buduje tylko Nano Home i Mesę ARM. Po kontroli
ABI publikuje `sgx_dri.so` oraz `nano-home` w `pd10-ota-latest` i
aktualizuje ich wpisy w manifeście. Obrazy w manifeście nadal wskazują
ostatnie pełne wydanie. Test wymaga działającego systemu z Mesą ARM,
dopasowanego do SONAME i wersji runtime aktualnego wydania GitHub.

Po zielonym kroku publikacji wybierz **Sprawdź GitHub** i **Aktualizuj (GitHub)**
w Nano Home. Na telefonie możesz użyć panelu `http://IP-TABLETU:8080`
i przycisku **Aktualizuj UI w RAM** w sekcji aktualizacji GitHub.
W `home.txt` wpis `[mesa-gl] OTA DRI loaded` podaje ścieżkę
załadowanej biblioteki. Wpisy `sa9` pokazują wyniki prób rejestrów.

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
