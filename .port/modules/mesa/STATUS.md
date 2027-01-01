# STATUS — Mesa na PD10

Build `b481-753e574` zaliczył sprzętowe EGL/GLES2 i FBO. W Nano Home
`r0/r1/r2` przeszły oba kolory, a `r5-a` zwrócił `40b0e0` po `r2-b`.
Wszystkie odczyty SA9 dały `c760ac` przy poprawnych submitach. Testy
uniformów, gradientu i blendu zostawiły renderer `CPU_SAFE`.

Kolejny test zapisuje w `home.txt` dwa zestawy wyników.

- `[mesa-gl] sa9` zachowuje kontrolny `d03080` i diagnostykę LIMM/DOUTD.
  Próby `r0/r1/r2/r5` mają różne kolory. Kolejność `r2-a, r5-a, r5-b, r2-b`
  sprawdza przejście w obie strony. Drugie odczytanie kontroluje osobny
  kolor tła. `prev_match=1` oznacza zgodność piksela z wynikiem z poprzedniej
  próby, co pomaga odróżnić zatrzymanie klatki od błędnej wartości rejestru.
- `[mesa-gl] uniform-probe` używa tego samego fragment shadera co test `fsu`.
  Najpierw zmienia uniform w dwóch osobnych submitach, potem w dwóch
  rysowaniach w jednym submicie. Log zawiera oczekiwane piksele, tło, IRQ,
  BIF i tryb SA. Kryterium włączenia `GPU_UI` weryfikuje pełną scenę Nano Home.

Wersja obrazu narzędziowego Mesy to 21. Logi `home.txt`,
`mesa-probe.txt`, `sgx-nano-home.txt` i `sgx-kms.txt` są w eksporcie SMB.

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
