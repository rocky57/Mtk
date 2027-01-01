# STATUS — Mesa na PD10

Build `b477-4879b88` zaliczył kontrolę `d03080`. Dwie próby DOUTD
z deskryptorem `0x00600903` zakończyły się z `rc=0`, `irq=1`,
`bif=00008000/00000000`, ale obie dały `fffffc`. W trybie 3
`fsc=1ae733`, `fsu=00ff00`, a mieszanie i gradient nadal nie przeszły.
KMS zakończył kwalifikację w fazie BASIC. Nano Home wybrało `CPU_SAFE`.

W nowej macierzy `home.txt` zawiera wpisy `[mesa-gl] sa9`:
- `control` zachowuje działający kwadrat i oczekuje `d03080`.
- `or-a/b` wykonują drzewo OR z b477 na znanych rejestrach tymczasowych.
- `limm-a/b` czytają bezpośrednio SA9 po załadowaniu przez wtórny USSE
  w wariancie bez PHAS.
- `doutd-a/b` używają `0x00600903`, a `doutd-b25-a/b` używają
  `0x02600903`. Obie pary wysyłają cztery słowa od SA9. Główny shader
  czyta tylko SA9 i ma ten sam kod co w próbach LIMM.

Próby A i B oczekują odpowiednio `b06090` i `40b0e0`. Wynik wymaga
`submitted=1`, `rc=0`, niezerowego IRQ i czystego BIF. Błąd submitu
kończy zestaw. Czysty submit z niepoprawnym kolorem pozwala uruchomić
pozostałe warianty. Wynik jednej pary nie zastępuje testów pełnego UI.

Jeśli tylko DOUTD z bitem 25 przejdzie, ten wariant kwalifikuje się do
sprawdzenia uniformów Mesy w następnym kroku. Jeśli bezpośredni odczyt
LIMM działa, a obie pary DOUTD zawodzą, dalsze próby powinny rozdzielić
źródło transferu i stan zadania secondary. W obu przypadkach istniejące
testy obrazu i KMS nadal rozstrzygają wybór renderera.

Wersja obrazu narzędziowego Mesy to 19. Istniejący eksport SMB
przekazuje `home.txt`, `mesa-probe.txt`, `sgx-nano-home.txt`
oraz `sgx-kms.txt`.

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
