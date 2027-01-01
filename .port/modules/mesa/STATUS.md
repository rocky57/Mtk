# STATUS — Mesa na PD10

Build `b481-753e574` zaliczył sprzętowe EGL/GLES2 i FBO. Szybkie OTA
załadowało `sgx_dri.so` z `/run/pd10/ota/lib`. W Nano Home oba odczyty
`r5` miały kolor `4c6484` z wcześniejszej próby `r1-b`, przy poprawnym
kolorze tła w obu klatkach. Odczyty SA9 dały `c760ac` przy poprawnych
submitach. Uniformy zwróciły `00ff00` w trybach 0 i 3, a renderer
pozostał w `CPU_SAFE`.

## Próba z głównym zadaniem PDS

Próby `r5` ustawiają teraz rozmiar obiektu (`psize`) na co najmniej 8.
Rejestry tymczasowe próby pary mają pojemność 8, 12 lub 16 zarówno w
słowie obiektu, jak i w DOUTU. Samo zwiększenie pola DOUTU w poprzednim
OTA zostawiało cztery rejestry po stronie obiektu.

`primary-pa-summary` sprawdza dwa markery odczytane z `pa16`, które
wypełnia DOUTA w głównym zadaniu PDS. Dopiero dwa poprawne odczyty
kwalifikują tryb 6. Ten tryb pozwala prostym shaderom fragmentów
odczytać do 16 słów uniformów i literałów z `pa16..pa31`. Obiekt dostaje
odpowiadający rozmiar PA i podaje aktualne dane osobno dla każdego
bloku uniformów. Shadery z próbkowaniem tekstur, indeksowaniem SA,
blokami pamięci, `discard` albo zapisem głębi zachowują dotychczasową
ścieżkę. `pa_load` w `[sgx_ht]` podaje bazę PA i liczbę słów.

Tryb 6 wymaga pozytywnej weryfikacji pełnej sceny oraz wszystkich
czterech pikseli `uniform-summary`. Raport uniformu wymaga potwierdzenia
`primary=1` z submita, świeżego tła, IRQ i prawidłowego BIF. Przy braku
kwalifikacji start nadal sprawdza dotychczasowe tryby i zachowuje CPU_SAFE.
Szeroki sweep SA 1–4 pozostał w wynikach z poprzedniego testu; obecny OTA
powtarza tylko wariant odniesienia SA=1. Wersja obrazu narzędziowego Mesy to 24.

## Wynik matrycy po restarcie tabletu

- Po kilku inicjalizacjach pierwsza sesja OTA zwracała `-ENOSPC` przy
  `BO_CREATE` oraz alokacji puli PDS. Próby zakończyły się przed submitem.
- Po restarcie matryca wykonała 45 prób rejestrów i wszystkie próby GLSL.
  Pula tymczasowa 8, 12 i 16 dała po 2/4. `r1` zwracał oczekiwany kolor,
  a `r5` odczytywał kolor poprzedniego testu `r1`, przy aktualnym tle.
- SA9 dało `0/2` w każdej z trzech ścieżek i dla każdej alokacji 1–4.
  Uniformy dały `0/4` przy każdej alokacji w trybach 0 i 3. Zadania miały
  `rc=0`, `irq=1` oraz `bif=00008000/00000000`. Nano Home zgłosiło `CPU_SAFE`.

Poprawka w tym OTA zamyka GEM po oddaniu ostatniego odwołania, usuwa
lokalne mapowania i oddaje pule przy zamykaniu winsys. Przypięta Mesa
zamyka również kontekst i plik DRM, gdy PD10 odtwarza ekran EGL. Wpis
`[sgx_pd10] device teardown mm_pages=A->B` raportuje globalną liczbę
stron GPU wokół zwalniania pul. Własność bufora prezentowanego przez
KMS jest rozliczana niezależnie przez odwołania sterownika.

## Odczyt czterech rejestrów PA z iteratorem i bez niego

Na tablecie tryb 6 dał dwa poprawne odczyty `r5`, 12/12 prób pary
`r1/r5` i 2/2 odczyty pojedynczego `pa16`. Weryfikacja sceny pokazała
poprawny blend i pojedynczy kolor uniformu (`fsu=1a67e5`), lecz cztery
odczyty zmienianego uniformu dały `001f00`. Przy `primary=1` i poprawnym
IRQ nadal zawiodły gradient i tekstura z modulacją. Nano Home wybrało
`baseline`.

Nowa próba używa 24 rejestrów na piksel, tej samej wielkości co shader
GLSL z czterema uniformami. W jednym zadaniu PDS wysyła cztery DOUTA do
`pa16..pa19`. Każdy odczyt wykonuje osobny krótki shader USSE, dla dwóch
palet i obu ustawień iteratora DOUTI. Identyczny format obiektu i stałe
współrzędne UV obowiązują w obu wariantach. Osobny odczyt `pa0` ma
potwierdzić, że iterator faktycznie dostarczył współrzędną.

W `home.txt` `pa-matrix-summary` podaje osobno dwa wyniki po 8 prób.
`pa-iterator-control` podaje wynik kontrolnego odczytu `pa0`, a `match_pa`
w poszczególnych wierszach pokazuje, z którym markerem zgadza się piksel.
Zaliczenie wymaga właściwego koloru, aktualnego tła i poprawnego zadania
GPU. Wyniki tej próby służą do diagnozy. Aktywacja GPU UI nadal podlega
pełnemu testowi sceny i uniformów.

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
załadowanej biblioteki. Podsumowania i szczegóły wszystkich prób są w tym samym pliku.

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
