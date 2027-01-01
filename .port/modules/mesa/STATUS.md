# STATUS — Mesa na PD10

Baza poprawki to 3366cc6. W b474-103d824 kontrola r0 zwróciła
d03080 zgodnie z oczekiwaniem. Wszystkie cztery próby SA9 zwróciły
22175d, mimo zmiany danych wejściowych i SKIPINV. Testy mieszania
i gradientu zakończyły się błędem. KMS zapisał PHASE=BASIC,
PRESENT=DRM_KMS_CPU, DIRECT_KMS=0 i CONFIRMED=0.

Nowa próba używa jednego kwadratu 16 na 16 pikseli i dwóch słów
roboczych w buforze parametrów tej klatki. Program zapisuje do nich
sygnaturę 53475831 i odczytaną wartość. Kontrola robi oba zapisy
w zadaniu głównym z r0. Próby wtórne zapisują sygnaturę i odczyt PA9
w tym samym zadaniu, które ładuje PA9. Zadanie główne czyta SA9
do piksela. Słowa mają początkowo wartość 11111111. Po udanym
zakończeniu 3D backend wypisuje [sgx-sa9] gpu_store.

| Wynik | Co można sprawdzić |
| --- | --- |
| Kontrola zapisuje sygnaturę i kolor, a zadanie wtórne zostawia 11111111 | Ślad po wykonaniu zadania wtórnego jest niedostępny. Sprawdzenia wymaga uruchomienie zadania i dostęp do zapisu z tego zadania. |
| Zadanie wtórne zapisuje sygnaturę, lecz zły odczyt PA9 | Zadanie wykonało zapis do RAM. Sprawdzenia wymaga instrukcja zapisu lub odczytu PA9. |
| Odczyt PA9 jest poprawny, a piksel SA9 błędny | Zapis i odczyt lokalnego PA9 działają. Problem pojawia się przy przekazaniu wartości do zadania głównego lub jego odczycie SA9. |

Para limm-a/b używa PHAS. Para no-phas-a/b wykonuje to samo bez PHAS.
Jeżeli oba piksele z pary no-phas będą poprawne, Nano Home sprawdzi
tryb 5. Tryb 5 ładuje pełen blok SA bez PHAS, z takim samym polem
tymczasowych rejestrów DOUTU i z NO_LIT32. Pozostaje aktywny po
przejściu istniejącej kwalifikacji mieszania, gradientu, tekstury
i shaderów fragmentów. Po niepowodzeniu zostają próba trybu 3 i
dotychczasowe reguły wyboru GPU lub CPU.

Wersja obrazu narzędziowego Mesy to 17. Builder nadal używa
powervr_sgx w rewizji 7b957a3bd9cda71b58ea35d49986b8c60e7e9df7.
Weryfikacja urządzenia obejmuje [mesa-gl] sa9, [sgx-sa9] gpu_store,
[mesa-gl] verify i wybrany tryb w home.txt. Przy uruchomieniu
sprzętowym licznik CONFIRMED w sgx-kms.txt powinien rosnąć.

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
