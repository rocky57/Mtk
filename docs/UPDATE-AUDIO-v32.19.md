# PD10 v32.19: naprawa PREPARE i inicjalizacja PCM według Androida

## Zakres i baza

Baza źródeł: `65c7eea3a51a872663fb5f3b3495e91c350e0c1c` (`main`, v32.18).
Runtime po poprawce: `current/payload/runtime-version` = `v32.19`.
Aktualizacja dotyczy audio oraz przenośnego uruchomienia istniejącej bramki
testów. Nie zastępuje całego sterownika wersją historyczną. Kod transportu,
zegarów, SYSRAM, IRQ, aplikacji i sterowania wzmacniaczem zachowuje dotychczasowe
kontrakty. W tym wydaniu nie powstaje automatycznie nowy obraz Recovery.

## Przyczyna regresji PREPARE

W plikach `audio-test*.txt` z `Archiwum (3).zip` PCM kończy się błędem
`PREPARE errno=77 (EBADFD)`. Pierwszy zapis ma `ATTEMPT=0`, więc nie doszło
jeszcze do wykonywania sprzętowego profilu. SHA-256 archiwum:
`d8b3f2743eedfe006a1ad4ea75f85de9dd5dc08bb1151265af578c798b41c8ed`.

`pcm_open()` przypisywał `a->stream` tylko wtedy, gdy
`snd_pcm_hw_constraint_integer()` zwracało dokładnie zero. Tymczasem
Linux 5.19 zwraca również dodatnie `1`, kiedy poprawnie ustawia nowy warunek.
ALSA akceptuje taki wynik otwarcia. W v32.18 późniejsze `pcm_prepare()`
wymaga zapisanego właściciela, dlatego natychmiast odrzuca poprawnie otwarty
strumień. Ten wadliwy warunek istniał również w źródłach v32.14 i v32.17;
cofnięcie całego pliku nie usuwałoby przyczyny.

Źródła API:

- [snd_pcm_hw_constraint_integer w Linux 5.19](https://github.com/torvalds/linux/blob/v5.19/sound/core/pcm_lib.c)
- [snd_interval_setinteger: sukces 0 lub 1](https://github.com/torvalds/linux/blob/v5.19/include/sound/pcm_params.h)
- [snd_pcm_open_substream: błędem jest wartość ujemna](https://github.com/torvalds/linux/blob/v5.19/sound/core/pcm_native.c)

Poprawka zapisuje właściciela po każdym nieujemnym wyniku i zwraca `0`
po poprawnym otwarciu. Ujemny kod nadal kończy operację błędem. Kontrola
właściciela w `prepare()` pozostaje aktywna.

Stary hostowy model ALSA zawsze zwracał `0`, więc nie odtwarzał tego przypadku.
Poprawiony model i test prawdziwych callbacków wykazały:

```text
stary sterownik: open=1 prepare=-77 owner_bound=0
nowy sterownik:  open=0 prepare=0   owner_bound=1
```

Jest to odtworzenie i naprawa programowego błędu; nie wynik odsłuchu PD10.

## Zmiany oparte na logach Androida

Pomiary `idle`, `mp3-low`, `mp3-high` i `stopped` porównano z
`AudDrv_probe()` kernela GPL MT6575. Szczegóły, sumy źródeł i ograniczenia
opisano w [AUDIO-SOURCE-PROFILE.md](../current/payload/native/AUDIO-SOURCE-PROFILE.md).
Do repo trafiają wyłącznie wybrane wartości rejestrów w
`native/fixtures/pd10-stock-pcm-20261218.json`.

| Pole PCM | Zmiana | Uzasadnienie |
| --- | --- | --- |
| `CONN4[31]` | Ustawienie bitu z zachowaniem pozostałych pól | Pomiar PD10 i inicjalizacja GPL |
| `SRC2_1` | Pełna inicjalizacja `0x83000603` | Usunięcie odziedziczonych bitów `0x0c000000`; właściwe kodowanie 48 kHz |
| `SRC2_2` | `0xf000ffff` | Przywrócenie pominiętego dolnego `0xffff`; zachowane dotychczasowe górne wzmocnienie |
| `SDM_GAIN_STAGE` | Pełne `0x00000010` | Usunięcie odziedziczonych pól `0x7f00`; zachowane tłumienie −6 dB |

Android odtwarzał w zarejestrowanych pomiarach z kodowaniem 44,1 kHz
(`DAC_CON1=0x80009`, `SRC2_1=0x73000603`). Sterownik pozostaje przy 48 kHz,
stereo, S16_LE; istniejący odtwarzacz przelicza obsługiwane wejścia MP3.
Nie kopiujemy kodów 44,1 kHz do strumienia 48 kHz. Wzmocnienie pozostaje
niższe od zaobserwowanego na Androidzie. Schemat profilu pozostaje w wersji 1,
zgodnej z resolverem; rewizję wydania określa `runtime-version`.

Tabela tonu sprzętowego oraz sekwencje ABB/NCP/LDO pozostają bez zmian:
migawka rejestrów nie ustala kolejności przełączeń zasilania. Profil zachowuje
status `SOURCE_DERIVED_UNVERIFIED`; nie zmienia polityki `auto` ani kwalifikacji
profilu `captured`.

## Samodzielny updater Termuxa

Plik dostarczany użytkownikowi: `Update-PD10-v32.19-Audio-Termux.sh`.
Zawiera gotowy patch i manifest identyfikatorów Git wszystkich zmienianych
plików. Do naniesienia zmian nie trzeba ponownie pobierać diagnostyki Androida.

```bash
bash Update-PD10-v32.19-Audio-Termux.sh
```

Można wskazać repozytorium lub zatrzymać się przed pushem:

```bash
bash Update-PD10-v32.19-Audio-Termux.sh --repo "$HOME/Mtk"
bash Update-PD10-v32.19-Audio-Termux.sh --no-push
```

Skrypt pobiera `origin/main`, tworzy osobny worktree i gałąź
`fix/pd10-audio-v32.19-*`, sprawdza dokładną treść plików wejściowych,
nakłada patch, wykonuje testy, commit i zwykły push. Nie ingeruje w istniejące
zmiany robocze użytkownika. Jeśli nowszy upstream zmienił plik objęty patchem,
zatrzymuje się przed jego podmianą. Zapisany commit pozostaje dostępny po
błędzie pushu; skrypt wypisuje dokładne polecenie ponowienia.

Git musi mieć ustawione `user.name` i `user.email` oraz uwierzytelnienie
uprawniające do pushu. Zależności testów instaluje standardowy `pkg` Termuxa.
Nie ma tokenów osadzonych w skrypcie. Pełny commit zostanie nadany lokalnie
po nałożeniu patcha na aktualny `main` i przejściu bramki.

W Termuxie bramka jest uruchamiana przez:

```bash
python3 tools/pd10-quality.py --compiler clang --timeout 1200
```

To jawny wybór dostępnego kompilatora, bez podszywania Clang pod GCC.
Bez argumentów polecenie nadal wykonuje GCC i Clang, tak jak dotychczasowe CI.
Zachowane są wszystkie testy i propagacja błędów. Raport wskazuje niewykonany
drugi kompilator. Testy używają prywatnego katalogu `TMPDIR` w katalogu przebiegu.
Limit całego polecenia testowego na telefonie wynosi 1200 s: sama grupa
Nano Home zajęła 258,5 s na hoście przygotowującym, niemal cały dotychczasowy
budżet 300 s. Domyślne CI zachowuje 300 s. Wewnętrzne limity sprawdzanych
operacji, asercje i propagacja błędów pozostają takie same.
Nieudany test blokuje commit i push; aktualizacja nie ma trybu omijania testów.

## Co sprawdzono i co musi sprawdzić urządzenie

Testy regresji wykonują produkcyjny sterownik w modelu hosta: otwarcie,
parametry, `PREPARE`, start, stop, zamknięcie, ponowienie po błędzie,
konkurencyjne otwarcie i przywracanie rejestrów. Nowy test rozpoczyna od
niezerowych SRC2/SDM, sprawdza dokładny stan po `PREPARE` oraz powrót do
poprzednich wartości po zatrzymaniu. Wymusza również błędy odczytu czterech
poprawionych pól i sprawdza wyciszenie oraz rollback.

Wyniki środowiska przygotowującego patch są zapisane niżej. Kompilacja ARM,
realny obraz Recovery i jego limit 6 291 456 B, QEMU oraz odsłuch fizycznego
PD10 wymagają oddzielnej walidacji. Push gałęzi nie oznacza gotowości do merge
ani potwierdzenia dźwięku.

Po buildzie v32.19 na PD10 należy sprawdzić istniejące testy 440 Hz i 1000 Hz,
ciszę, kanały, MP3 oraz powtarzane START/STOP. Nowe logi powinny pokazać wejście
do `pcm-prepare` i `MODE=PCM`; sam wzrost liczników DMA/IRQ nie zastępuje odsłuchu.
Zachować logi faktycznie użytego wariantu D0/D3/D4/D5. Nie interpretować
ostatniego `MODE=HARDWARE_TONE` jako wyniku próby PCM.

## Wyniki przygotowania, 2026-12-19

Środowisko: Linux x86_64, GCC 14. Testowano także źródła odtworzone z
rzeczywiście osadzonego patcha. Baza wejściowa pozostaje wskazanym wyżej
SHA upstream; wynikowy commit powstaje u użytkownika podczas uruchomienia.

| Kontrola | Wynik |
| --- | --- |
| Produkcyjny sterownik w modelu hosta, GCC, captured fixture i source profile | PASS, 57 grup asercji łącznie; w tym nowe przypadki ALSA i rollbacku |
| `native/test-audio-source-profile.py`, GCC | PASS, 10 testów |
| `media/test-pcm-io.py`, GCC | PASS, 37 grup obsługi PCM/MP3 |
| `nanonet/test-net.py`, GCC/OpenSSL | PASS, 33 testy usług i współpracy z budzikiem |
| Pełne `python3 tools/pd10-quality.py` | Zwróciło 1: 21 kontroli PASS, 13 FAIL wskutek braków środowiska |
| Przyczyny powyższych FAIL | 12 prób z Clang: brak kompilatora; `media/test-media.py`: brak pakietów deweloperskich libjpeg/libpng/libmpg123 |
| Updater, rzeczywiste lokalne repozytoria Git na Linuxie | PASS, 6 testów: zachowanie zmian, konflikt upstream, FAIL jakości, FAIL pushu, no-push i extract |
| Składnia Bash, odtworzenie paczki, `git apply --check --index`, sumy 10 plików i możliwość odwrócenia patcha | PASS |
| GCC i Clang w docelowym CI, fizyczny Termux, ARM eMMC/Recovery, limit rozmiaru, QEMU, PD10 | NOT RUN w tym środowisku przygotowania |

Pełna bramka nie otrzymuje statusu PASS. Instalacja brakujących bibliotek
w środowisku przygotowania była niedostępna; nie zmieniono testów w celu
ukrycia braków. Updater instaluje właściwe zależności Termuxa i wykonuje
bramkę dla dostępnego kompilatora; CI zachowuje oba kompilatory.
STATUS DO MERGE: **NOT READY**, do czasu przejścia wymaganych bramek.
To gotowy do zastosowania patch źródeł i wysłania gałęzi po lokalnych
testach, a nie zweryfikowany sprzętowo obraz.
