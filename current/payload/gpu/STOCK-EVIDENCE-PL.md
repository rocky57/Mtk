# P2/P3: odzyskanie oryginalnego audio i pakietu SGX

`collect-stock-evidence.py` kopiuje rzeczywiste pliki z rozpakowanego Androida
lub z podłączonego stock PD10. Powstaje prywatny katalog do pracy nad portem.
Sam wynik kolektora nie oznacza działającego dźwięku ani akceleracji w Linux 5.19.
Narzędzie jest opcjonalne: zwykła aktualizacja i kompilacja nie wymagają ADB.

## Wcześniej rozpakowany ROM

Uruchom z katalogu repozytorium, podając katalog główny rootfs albo sam katalog
`system` zawierający `lib`:

```bash
python3 current/payload/gpu/collect-stock-evidence.py \
  --from-dir "$HOME/rom-pd10/system"
```

Narzędzie nie rozpakowuje archiwów, obrazów partycji ani sparse image. Wejście
musi już zawierać zwykłe pliki. Nie modyfikuje wejścia. Pomija symlinki i ścieżki
poza jawną listą katalogów bibliotek, modułów i programów PVR.

Nazwa ROM-u, zgodny SoC albo napis `yecon75_tb_ics` nie potwierdzają zgodności
wszystkich binariów z fizycznym egzemplarzem. W szczególności materiał
`iDn7_20121123.rar` należy traktować jako kandydat innego wariantu, dopóki nie
zostanie porównany z właściwym PD10. Tryb `--from-dir` zapisuje
`board_match=UNVERIFIED_IMAGE_VARIANT` i nie tworzy aktywnego profilu audio.

## Podłączony stock PD10

Po stronie hosta potrzebny jest Python 3 i ADB. W Termuksie pakiety można
zainstalować poleceniem `pkg install python android-tools`. Połączenie ADB musi
już być skonfigurowane i autoryzowane. Sam fakt uruchomienia Termuksa na tablecie
nie zapewnia dostępu ADB do tego tabletu.

```bash
python3 current/payload/gpu/collect-stock-evidence.py
```

Przy wielu urządzeniach dodaj `--serial IDENTYFIKATOR`. Identyfikator nie trafia
do manifestu. Kolektor sprawdza `ro.product.board=yecon75_tb_ics`; jest to wskazówka
zgodności urządzenia, a nie dowód zgodności ABI. Używa wyłącznie odczytów ADB
oraz `adb pull`. Nie uruchamia odzyskanych binariów i nie żąda `adb root`.

Opcja `--audio` dodaje interaktywny odczyt istniejącego `/proc/audio` i metadanych
strumienia z AudioFlinger:

```bash
python3 current/payload/gpu/collect-stock-evidence.py --audio
```

Najpierw zatrzymaj odtwarzanie. Po pierwszym komunikacie uruchom ręcznie dźwięk
na wbudowanym głośniku i potwierdź dopiero, gdy go słyszysz. Narzędzie odczytuje
próbkę idle i pięć próbek aktywnych; niczego nie zapisuje do rejestrów i samo nie
włącza wzmacniacza. Zachowuje tylko pola potrzebne przez istniejący walidator
`native/audio-profile.py`, bez nazw klientów, utworów, pakietów lub pełnego dumpu
AudioFlinger.

Stan `LIVE_PROFILE_VALIDATED` wymaga prawdziwych próbek spełniających reguły tego
walidatora: PCM16 stereo, 44100/48000 Hz, aktywny DAC i strumień audio, stabilna
konfiguracja oraz poruszający się wskaźnik DL1. Powstałe nagłówki są w prywatnym
`audio-profile/`; skrypt nie kopiuje ich do repozytorium ani automatycznie do
obrazu. Nadal trzeba zweryfikować odtwarzanie na docelowym kernelu. Nieudana
walidacja nie tworzy profilu zastępczego.

## Wynik i kwalifikacja

Domyślne miejsce wyniku to nowy katalog
`$HOME/.local/share/pd10-stock/ZNACZNIK-CZASU-LOSOWY-ID`. Można użyć
`--output /nowy/prywatny/katalog`. Katalog docelowy musi być nowy, poza drzewem
wejścia i poza dowolnym checkoutem Git. Katalog ma uprawnienia `0700`, a pliki
`0600`. Używaj prywatnego katalogu Termuksa, który zachowuje te uprawnienia.

Wynik zawiera:

- `files/`: znalezione biblioteki EGL/GLES/PVR, oryginalne moduły i programy PVR
  oraz dostępne zależności `DT_NEEDED`, z zachowaniem ścieżek źródłowych;
- `manifest.json`: SHA256, rozmiary, ELF32/ARM/EABI, flagi ABI float, interpreter,
  SONAME, zależności i oryginalne `vermagic`/wersje modułów;
- `SHA256SUMS`: sumy wszystkich zebranych plików i raportów;
- opcjonalnie `audio/` i zwalidowany `audio-profile/`.

Parser sprawdza granice struktur ELF i odrzuca obce architektury, uszkodzone
tablice oraz niebezpieczne nazwy zależności. Nie używa `ldd` ani loadera.
Gdy występuje kilka różnych bibliotek o tej samej nazwie, zachowuje kandydatów
i zgłasza niejednoznaczność. Braki zależności i błędy są jawne w manifeście.
Limity to 32 MiB na plik, 128 plików i 256 MiB całego przechwycenia.

Kod wyjścia 0 oznacza zapis wyniku kolekcji. Sprawdź `files`, `errors`,
`missing_dependencies`, `ambiguous_dependencies` i `candidate_components`
w manifeście; sukces polecenia nie oznacza kompletnego stosu GPU. Pola
`gpu_3d_verified` i `linux_5_19_abi_verified` pozostają `false`.

Materiał pozwala porównać DDK i ABI, ustalić brakujące zależności oraz rozpocząć
konkretną integrację interfejsu kernel/userspace. Moduły stock z Linux 3.0 nie są
modułami Linux 5.19. Biblioteki Androida zależne od Bionic wymagają odpowiedniego
środowiska wykonawczego lub portu; samo skopiowanie ich do systemu z glibc tego
nie zapewnia. Nie publikuj odzyskanych binariów razem z publicznym repozytorium.

## Testy bez sprzętu

```bash
python3 current/payload/gpu/test-stock-evidence.py
python3 current/payload/module/test-ncp1851-health.py
```

Test kolektora buduje syntetyczne ELF-y i symuluje odpowiedzi ADB; sprawdza
domknięcie zależności, uszkodzone metadane, ograniczenia ścieżek, uprawnienia,
SHA256 i użycie rzeczywistego walidatora audio. Nie zawiera stock binariów ani
gotowego profilu sprzętowego i nie wykonuje testu renderowania lub odsłuchu.

HEALTH ładowarki NCP1851 używa wyłącznie jednoznacznego `VBAT_OV` z rejestru
`0x08` i `TSD` z `0x09`. Są to rejestry sense tylko do odczytu; banki IRQ
`0x03..0x06` pozostają zabronione przez politykę odczytu. Brak tych dwóch błędów
oznacza `UNKNOWN`, ponieważ polaryzacja i okablowanie NTC wymagają potwierdzenia.
`TSD` opisuje układ ładowarki, nie zmierzoną temperaturę baterii. Podstawą są
NCP1851/D Rev.6, strony 19 i 26, oraz mapa rejestrów NCP1851 w źródłach MediaTek;
nie rozszerzaj tego dekodera na `GOOD` lub `COLD` na podstawie samych nazw bitów.

Źródła mapy rejestrów:

- [NCP1851/D Rev.6, oryginalny dokument onsemi u dystrybutora Avnet](https://my.avnet.com/wcm/connect/24f83051-900a-4b1f-85f8-58bccf7a16d4/NCP1851%2BDatasheet.PDF?CACHE=NONE&CVID=mpsVP9L&ContentCache=NONE&MOD=AJPERES), strony 19 i 26.
- [Nagłówek NCP1851 w drzewie kernela MediaTek](https://android.googlesource.com/kernel/mediatek/+/3be93a68c209393cfe24a842e2d5896a17ea37dc/drivers/misc/mediatek/power/mt6582/addon/ncp1851.h).
