# PD10 — natywne PCM, analog i głośnik, v32.11

Data: 2026-12-15. Repozytorium: `rocky57/Mtk`.
Baza paczki: commit `fa4a445b475ae6ef653e70106534553002faa282` (runtime v32.9).
Paczka jest skumulowana: zachowuje zmiany P0–P3 opisane w
`UPDATE-P0-P3-v32.10.md` i dodaje implementację audio poniżej.

## Co jest przygotowane

**Profil źródłowy obejmuje zwykłe odtwarzanie DL1 → DAC → analog → MT6329,
48 kHz, stereo, S16_LE.** Sterownik rejestruje PCM ALSA, kontrolkę głośności
i niezależny, ograniczony test generatora. Budowa nie wymaga uruchamiania
Androida ani aktywnego zrzutu z urządzenia.

`PD10_AUDIO_SOURCE_PCM_READY=1` oznacza, że konfiguracja trasy została
zaimplementowana i może być skompilowana. Pochodzenie pozostaje
`SOURCE_DERIVED_UNVERIFIED`, a wynik sprzętowy `UNVERIFIED`:
**ta paczka nie potwierdza jeszcze słyszalnego dźwięku na PD10.**

Brakujące mapowanie normalnego PCM ustalono statycznie w binarnym HAL-u
innego urządzenia z MT6575. Sekwencja analogowa pochodzi z GPL kernela
3.0.13; analog i sterowanie wzmacniaczem dodatkowo porównano ze stockowym
kernelem PD10. Nie przeniesiono okablowania innej płyty, jej GPIO ani
konfiguracji mikrofonów. Nie dołączono obcych binariów ani kodu HAL-a.

## Co zmieniło się w sterowniku

| Element | Zmiana | Uzasadnienie |
|---|---|---|
| Bias i dekoder ABB | Kolejne zapisy, w tym `AUDIO_CON9=0x52`, a następnie `0x57` | Snapshot końcowych wartości pomijał etap uruchamiania |
| NCP/LDO/GLB/NVREG | Zachowana kolejność uruchamiania i wyłączenia analogowego toru | Zgodna ze starym sterownikiem; bez arbitralnego wyłączania wspólnego zasilania |
| Trasa DL1 do DAC | `AFE_CONN1` bit 27 i `AFE_CONN2` bit 17 | Ustalenie ze zwykłego `AFE_MODE_DAC`, potwierdzone osobno przez funkcję stereo |
| Format/rate/master | `AFE_DAC_CON1`: maska `0x0018000f`, wartość `0x0008000a` | Master bit 19, stereo bit 20=0, kod DL1 48 kHz=`0xa` |
| SRC1 i SRC2 | SRC1 bit 0; SRC2 rate=`8`, upsampling×8, gain i SRC włączone, wyciszenie zdjęte | Kod częstotliwości SRC różni się od kodu w DL1 |
| SDM i FIFO | Konfiguracja SDM, udokumentowany gain `0x10`, FIFO ABB `0x8020` | Domknięcie cyfrowej drogi do wyjścia analogowego |
| Wzmacniacz MT6329 | Wyłączenie przed zmianami, maskowane zapisy i readback obu kanałów | Bez zapisów do ładowarki, ochrony i napięć regulatorów |
| Głośność ALSA | `Speaker Playback Volume`, kod 0–4 | 4 pozostaje dotychczasowym maksimum stock; 0 nie oznacza mute |
| Generator testowy | `Speaker Test Tone`, około pół sekundy | Pozwala sprawdzić analog i wzmacniacz niezależnie od DMA/PCM |
| Obsługa błędów | Dziennik kolejnych zapisów i cofanie w odwrotnej kolejności | Odtwarza stan także po powtarzanych zapisach i nieudanym readback |
| STOP i ponowne prepare | `sync_stop`, zakończenie odroczonych prac i wyłączenie wzmacniacza | I²C i oczekiwanie nie odbywają się pod spinlockiem |
| Odpytywanie DMA | Zastój lub spóźnienie o czas całego bufora powoduje XRUN | Sterownik nie zgaduje liczby utraconych obrotów bufora |
| Błędy probe | Zwolnienie bufora i włączonych zegarów oraz poprawna kolejność cleanup ALSA | Usunięcie wycieków po błędach inicjalizacji |

`prepare()` konfiguruje tor i wyzerowany bufor, sprawdza adresy DMA,
uruchamia samo AFE bez DL1 i pozostawia 150 µs na stabilizację, a potem
włącza wzmacniacz. Jest to adaptacja do podziału obowiązków ALSA oparta
na sekwencji uruchomienia AFE z GPL; nie jest kopią całego sterowania HAL-a.
Dopiero `trigger(START)` uruchamia DL1. Zwykłe PCM wyłącza generator testowy.

Test generatora używa udokumentowanego poziomu SDM `0x10` (−6 dB)
i najniższego kodu wzmacniacza, niezależnie od ustawienia głośności muzyki.
Ma stały czas 500 ms po rozgrzaniu wzmacniacza. Nie uruchamia się
samoczynnie i jest wykluczony z otwartym strumieniem PCM.

Przy wyłączaniu maski obejmują tylko pola faktycznie zapisane przez daną
ścieżkę. Test generatora nie zmienia niezapisanego SRC1; PCM nie zmienia
niezapisanej konfiguracji generatora `AFE_UL_SRC_1`.

Jeżeli zatrzymania DMA nie da się potwierdzić, bufor i jego adresy pozostają
zarezerwowane do końca tego uruchomienia. Pamięć nie jest zwalniana pod
potencjalnie działającym DMA.

## Obsługa na PD10

W `HOME → Settings → Audio settings` są dwa osobne testy:

- **TEST SOUND**: odtwarzanie przez PCM, obejmujące drogę próbek z pamięci.
- **TEST AMPLIFIER**: sprzętowy generator na około pół sekundy, niezależny
  od DMA. Zakończenie polecenia nie jest potwierdzeniem odsłuchu ani PCM.

Budzik zachowuje pierwszeństwo. Test sprzętowy nie jest używany jako
zastępstwo alarmu ani odtwarzania MP3. Gdy w trakcie testu nadejdzie alarm,
usługa przerywa proces testowy; ograniczony generator kończy swoją operację
w sterowniku. Normalny test PCM i test wzmacniacza nie mogą uruchamiać się
jednocześnie.

Ten sam mechanizm jest dostępny z konsoli uruchomionego Linuxa PD10:

```sh
/usr/bin/pd10-audio-control status
/usr/bin/pd10-audio-control volume 0
/usr/bin/pd10-audio-control volume 4
/usr/bin/pd10-audio-control tone
```

Narzędzie znajduje kartę po identyfikatorze `PD10-native`, bez założenia,
że jest kartą numer 0. Używa bezpośrednio ioctl ALSA, więc nie wymaga
`amixer` ani `libasound`. Sprawdza typy, dostęp, zakres i odczyt zwrotny
kontrolek. Więcej niż jedna pasująca karta jest błędem.

To są polecenia dla nowego systemu na **PD10**, nie dla Androida telefonu,
na którym działa Termux.

## Builder i pochodzenie konfiguracji

`source` jest teraz domyślnym trybem `PD10_AUDIO_NATIVE` w wrapperze,
rebuildzie, narzędziach CI oraz obu workflowach ARM. Resolver generuje
osobny nagłówek wyboru i usuwa starą tabelę ewentualnego live capture.
Stan konfiguracji jest jawny:

```text
AUDIO_PROFILE_KIND=SOURCE_DERIVED_UNVERIFIED
AUDIO_PCM_ROUTE_READY=1
AUDIO_HARDWARE_OUTPUT=UNVERIFIED
```

| Tryb | Znaczenie |
|---|---|
| `source` | Domyślny profil statyczny: PCM, analog i generator |
| `auto` | Dotychczasowe szukanie zwalidowanego aktywnego profilu, a przy jego braku diagnostyka |
| `live` lub `1` | W wrapperze wymaga zwalidowanego aktywnego profilu PCM |
| `0` | Wyłącza native audio |

Jawne `PD10_STOCK_AUDIO` ma pierwszeństwo; błędna zawartość zatrzymuje
budowę. Walidator nadal wymaga aktywnego PCM, zmieniającego się kursora DMA,
zgodnego formatu i pełnej dozwolonej tabeli. Dane statyczne nie są
przedstawiane jako przechwycenie z tabletu.

Po rzeczywistym Kbuild bramka sprawdza ELF ARM, wersję kernela 5.19,
importy ALSA oraz `.modinfo` z pochodzeniem profilu. Przy obecnym profilu
wymaga także symboli `snd_pcm_new`, `snd_pcm_set_ops` oraz
`snd_pcm_period_elapsed`. Kompilacja samej gałęzi `READY=0` nie przejdzie.

Raport `audio-arm-build.txt` i SHA256 sterownika, nagłówków, modułu oraz
klienta trafiają do artefaktów **eMMC i Recovery**. `PASS` w tym raporcie
powstaje dopiero po kompilacji danego artefaktu; nie oznacza pomiaru dźwięku.
Pozostawiono również obsługę przyszłego profilu tylko z generatorem, lecz
w takim wariancie raport jawnie oznaczy PCM jako `NOT_IMPLEMENTED`.

## Źródła i logi

GPL MT6575:
[`4Fwolf/gs202-kernel-3.0.13`, commit `29337a97a71535fac5e0d31b5c862e2e76a7bc5b`](https://github.com/4Fwolf/gs202-kernel-3.0.13/tree/29337a97a71535fac5e0d31b5c862e2e76a7bc5b).
Wykorzystano `LouderSPKSound`, `AudDrv_Clk_On`, `AudDrv_probe` i funkcje
MT6329. Wartości normalnego routingu ustalono w publicznie dostępnym
[binarnym HAL-u MT6575 LG vee5ss](https://github.com/chijure-android-system-development/android_vendor_lge_vee5ss/blob/c8d3eb947c42f39dbaefc13eb444b139c1e7d200/proprietary/lib/libaudio.primary.default.so),
SHA256 `31207bfdbe1516b2db4fc504b81f5840b31af4385de50613aa1c193d36bb750a`.
Nie jest to HAL z samego PD10: zgodność ustawień dla tego SoC jest podstawą
kandydata, a działanie na tej płycie wymaga weryfikacji.

Pełne ścieżki, hashe, identyfikacja układu, punkty analizy, maski i granice
dowodów są w `current/payload/native/AUDIO-SOURCE-PROFILE.md`.
Do repozytorium trafia nasza implementacja oparta na faktach rejestrowych,
bez binariów, kodu HAL-a i listingu deasemblacji.

Ostatni przejrzany log urządzenia `PD10-USB-20261214-233427.log`, SHA256
`bec9e5a10528f62128940dc7759eabe5e7fed66a083120088d39e30adc4c2180`,
zawiera `DMA=PROGRESS valid=40 moves=40 STOP=OK`. Równocześnie zawiera
`No soundcards found`, zerowe `AFE_CONN0`–`AFE_CONN4` i informację,
że diagnostyka nie konfiguruje toru analogowego. Ten log potwierdza
przesuwanie DMA w starym teście, nie wcześniejsze działanie dźwięku.

Źródła API ALSA użyte w przeglądzie:
[Linux 5.19 pcm_lib.c](https://github.com/torvalds/linux/blob/v5.19/sound/core/pcm_lib.c),
[pcm_native.c](https://github.com/torvalds/linux/blob/v5.19/sound/core/pcm_native.c),
[init.c](https://github.com/torvalds/linux/blob/v5.19/sound/core/init.c).

## Weryfikacja kandydata

Hostowe testy sterownika kompilują produkcyjny plik C, podmieniając tylko
zewnętrzne API Linux/ALSA i urządzenia. Wykonują obie gałęzie: rzeczywisty
profil źródłowy PCM oraz tymczasowy syntetyczny profil live używany wyłącznie
w testach. Sprawdzają rejestry routingu/rate, kolejność i wykluczenie
PCM/generatora, głośność, błędy I²C/MMIO, rollback, trigger, STOP, ponowne
prepare, zawijanie kursora, spóźnione poll, kwarantannę DMA i błędy probe.

Osobno testowane są resolver, walidator live capture, klient ioctl,
profil źródłowy, obsługa przycisków w HOME, rzeczywisty przepływ żądań
nano-net oraz włączenie klienta do rootfs. Syntetyczny profil PCM powstaje
wyłącznie w katalogu tymczasowym testu i nie trafia do firmware.

Hostowy `tools/test-ci.py` przeszedł na pełnej kopii aktualnych plików,
uzupełnionej o niezmienione pliki historyczne i build-assets. Wszystkie
uzupełnienia sprawdzono względem Git blob SHA przypiętego upstream tree.
Test obejmuje importer, bootstrap, prawdziwy stary nagłówek obrazu MTK,
spakowanie pojedynczego Recovery oraz odrzucenie uszkodzonych i zbyt
wielkich obrazów. Jego mock Podmana nie wykonuje kompilacji ARM.

Centralna bramka obejmuje także wcześniejsze P0–P3: alarmy i sieć, RTC,
jednego właściciela PCM, MP3, UI, storage, stan ładowarki i kolektor.
Jej pełne lokalne uruchomienie zakończyło się kodem 1 wyłącznie z powodu
braku kompilatora `clang`: dziesięć wariantów Clang nie mogło się uruchomić.
Wszystkie dziesięć zestawów GCC i sześć pozostałych zestawów przeszły,
w tym 23 testy nano-net, 8 testów profilu źródłowego i 20 testów media
z rzeczywistymi bibliotekami JPEG/PNG/mpg123. Pełny gate nie jest więc
oznaczony jako PASS i nadal musi przejść w środowisku CI.
Testy hostowe nie zastępują buildu ARM, uruchomienia QEMU ani odsłuchu.
Bramki ARM i odsłuch muszą zostać ocenione na nowo po zbudowaniu tego
konkretnego kandydata; nie dziedziczy on statusu starszych obrazów.

## Jeden skrypt Termux

Pobierz `Update-Mtk-P0-P3-Audio-Termux.sh` do Downloads i uruchom:

```sh
bash ~/storage/downloads/Update-Mtk-P0-P3-Audio-Termux.sh
```

Skrypt zawiera źródła, patch, bazowe treści plików, instrukcję i sumy
SHA256. Wyszukuje repozytorium lub klonuje `rocky57/Mtk`, tworzy osobny
worktree od aktualnego `origin/main`, sprawdza zgodność historii, nakłada
zmiany i robi commit. Domyślnie wysyła nową gałąź i otwiera draft PR.
Wymagane workflowy uruchamia GitHub Actions.

Warianty:

```sh
bash Update-Mtk-P0-P3-Audio-Termux.sh --self-test
bash Update-Mtk-P0-P3-Audio-Termux.sh --local
bash Update-Mtk-P0-P3-Audio-Termux.sh --repo ~/Mtk
bash Update-Mtk-P0-P3-Audio-Termux.sh --extract ~/pd10-audio-review
```

`--self-test` sprawdza rzeczywiste nakładanie patcha i integralność;
nie jest testem sprzętowym. `--local` zachowuje gotowy commit bez wysyłania.
W razie konfliktu osobny worktree i stan aktualizacji pozostają do wznowienia.
Przerwanie w czasie commita nie tworzy drugiego commita przy ponowieniu.
Skrypt nie scala PR ani nie flashuje tabletu.

## Następny wynik potrzebny ze sprzętu

Po poprawnej kompilacji i uruchomieniu obrazu trzeba osobno sprawdzić
**TEST AMPLIFIER**, **TEST SOUND**, lokalny MP3 i budzik. Słyszalny generator
potwierdzi część analogową, lecz dopiero poprawny test PCM/MP3 obejmie
również trasę z pamięci. Należy też sprawdzić ponowne odtwarzanie po STOP
oraz poprawną szybkość dźwięku.

Pełny SGX/EGL/GLES, DVFS i Bluetooth/BlueZ pozostają osobnymi niedokończonymi
portami. Ta paczka ich nie przedstawia jako gotowych.
