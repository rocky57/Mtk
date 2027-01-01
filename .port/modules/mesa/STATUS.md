# STATUS — Mesa na PD10

Baza tego wydania to e2516f6. W logach b471 tryb 3 poprawił
fsc z ff00ff do 1ae733. Wynik fsu pozostał 00ff00, a test mieszania
i gradientu zakończył się błędem. Nano Home przeszło na CPU z
GPU_UI=0, DIRECT_KMS=0 i KMS_TEST=FAIL PHASE=BASIC, bez zakolejkowanego
page flipu z GPU.

Builder nadal używa powervr_sgx z rewizji
7b957a3bd9cda71b58ea35d49986b8c60e7e9df7. Wersja obrazu narzędziowego
Mesy wzrosła do 15, aby lokalny wrapper przebudował bibliotekę.

W trybie automatycznym Nano Home zaczyna od dotychczasowej konfiguracji.
Gdy test renderowania lub kolory shaderów fragmentów są błędne, otwiera
nowy kontekst EGL dla każdego kolejnego wariantu:

| Tryb | Zmiana |
| --- | --- |
| 4 | NO_LIT32 oraz słowa SA przekazywane wprost przez PDS DOUTA. |
| 3 | Flaga NO_LIT32 w kompilatorze fragmentów. Stałe trafiają do instrukcji LIMM. Shadery z uniformami nadal mogą ładować SA. |
| 1 | Zmniejszenie PDSTASK z 16 do 8 w HT_OBJ_CTL dla obiektów używających SA. |
| 2 | Co najmniej dwa bloki SA w HT_OBJ_CTL dla obiektów używających SA. |

Tryb 4 wzoruje się na udokumentowanym wtórnym zadaniu DOUTA ze stosu
SGX. Mieści do 47 słów w dostępnych parach DS0/DS1. Większe bloki
korzystają z istniejącego programu USSE LIMM. Zgodność transferu DOUTA
do rejestrów używanych przez shadery na PD10 wymaga testu sprzętowego.

Pierwszy wariant, który przejdzie odczyt pikseli po czyszczeniu,
rysowaniu, mieszaniu, teksturowaniu i gradiencie oraz test stałej
i uniformu we fragmencie, zostaje aktywny w procesie Nano Home.
Eksport bufora i page flip nadal przechodzą przez istniejące DRM/KMS.
Po odrzuceniu wszystkich wariantów Nano Home wraca do profilu bazowego
i jego dotychczasowych reguł wyboru GPU lub CPU.
Ustawienie SGX_SA_MODE w środowisku pozwala sprawdzić jeden profil.

Pakiet przeznaczony jest dla eMMC (BOOTIMG + SYSTEM). W home.txt pojawia
się [mesa-gl] sa-matrix selected=... oraz wynik odczytu pikseli i startu UI.
Po zastosowaniu obrazu na PD10 właściwy wynik obejmuje poprawne fsu,
mieszanie, gradient, wybór trybu 4 i rosnący licznik CONFIRMED w sgx-kms.txt.
Obowiązują dotychczasowe progi odczytu pikseli.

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
