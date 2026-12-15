# PD10 v32.11 — poprawka synchronizacji statusu Spotify w CI

## Baza i przyczyna

Baza: `rocky57/Mtk`, commit `68cbafd27d863cb6c3f32f91141d5fd49d62bf1c`,
po scaleniu portu audio i zmian P0–P3. Rewizja runtime pozostaje `v32.11`.
Przed edycją porównano 197 dostępnych plików roboczych z ich Git blob SHA
w drzewie tego commita; wszystkie były identyczne.

[Recovery 49544117900](https://github.com/rocky57/Mtk/actions/runs/49544117900)
zatrzymał się na `test_native_music_controls_use_whitelisted_spotify_worker`
dla akcji `spotify_saved`. Test zobaczył zakończony worker, lecz komunikat
muzyki nadal zawierał `Spotify request running; controls remain available.`.
Etap kompilacji ARM w tym przebiegu Recovery nie został uruchomiony.

W `reap()` kolejność była następująca:

1. Atomowy zapis `spotify-worker.txt = DONE` lub `FAILED`.
2. Osobny atomowy zapis końcowego komunikatu do `music-status.txt`.

Odczyt pomiędzy zapisami był dozwolony. Atomowość pojedynczego pliku nie
zapewnia wspólnej transakcji dla obu plików. Test czekał na pierwszy plik,
a następnie natychmiast sprawdzał drugi. Ten sam błąd dotyczył wyniku
niezerowego, zakończenia sygnałem i nieudanego `fork()`.

## Zmiana

- `current/payload/nanonet/nano-net.c`: komunikat HOME jest publikowany
  przed końcowym markerem workera. Dotyczy sukcesu, niezerowego kodu,
  sygnału i nieudanego utworzenia procesu. Obsługa procesów i żądań
  sieciowych pozostaje asynchroniczna.
- `current/payload/nanonet/test-net.py`: oczekiwanie obejmuje oba końcowe
  statusy i nowy wpis właściwego żądania w dzienniku testowego API.
  Zachowano asercje endpointów, liczby wywołań, treści list, błędów oraz
  braku sekretów. Nie wydłużono timeoutów i nie dodano stałych opóźnień.
- `current/payload/nanonet/test-spotify-status.c`: deterministyczny test
  produkcyjnego `reap()` i `spotify_start_worker()`. Używa rzeczywistych
  procesów potomnych, `waitid(..., WNOWAIT)` oraz obserwatora rzeczywistego
  `rename()`. Kontroluje stan dokładnie po publikacji końcowego markera.
  Obejmuje `exit(0)`, `exit(1)`, `SIGTERM` i błąd `fork()`.
- Niniejszy raport opisuje zakres, bazę oraz weryfikację poprawki.

Test C jest kompilowany wyłącznie przez hostowy `test-net.py`. Nie jest
dołączany do binarnego demona na tablecie. Istniejące workflow automatycznie
uruchamiają go z GCC/Clang oraz w wariancie mbedTLS. Test wymaga prywatnego,
pustego katalogu przekazanego przez `tempfile` i ma limit 30 sekund.

Zmiana dotyczy publikacji statusów. Nie zmienia profilu rejestrów audio,
PCM, routingu, PMIC, sterowania wzmacniaczem ani zakresu P0–P3.

## Dowody odtworzenia

Oryginalny `nano-net.c`: SHA256
`6ebf155428a720842f7e867bcac36887e524d2536ff3dfbd30a06377eb69149c`.
Po poprawce: SHA256
`5f8913a975913e37688b29877cbdbb124982f6d5326971c7fdc5bdc352d933d5`.

| Próba | Oryginalny kod | Poprawiony kod |
| --- | --- | --- |
| Zewnętrzny obserwator: rzeczywisty demon zatrzymany przez SIGSTOP zaraz po terminalnym rename, sukces `spotify_saved` | `DONE` i stary komunikat `running`; FAIL | `DONE` i końcowy `completed`; PASS |
| Ten sam obserwator, `spotify_pause` z HTTP 403 | `FAILED` i stary `running`; FAIL | `FAILED` i końcowy `request failed`; PASS |
| Nowy test C: sukces, exit1, sygnał, błąd fork | Wyścig odtworzony we wszystkich czterech przypadkach; exit1 | Cztery przypadki PASS; exit0 |

Po wznowieniu przez SIGCONT także oryginalny demon dochodził do końcowego
komunikatu. Odróżnia to wyścig publikacji od zawieszonego żądania Spotify.
Próby wykonano na GCC/OpenSSL bez rzeczywistego konta Spotify.

## Wykonana weryfikacja lokalna

| Kontrola | Wynik |
| --- | --- |
| `test-net.py`, GCC/OpenSSL | 24 testy PASS, 102,125 s; obejmuje pierwotny przypadek CI i nowy test publikacji |
| Pozostałe zestawy GCC w `tools/pd10-quality.py` | 9 zestawów PASS, w tym produkcyjny sterownik audio pod hostowym harness |
| Sześć pozostałych zestawów centralnej bramki | PASS: sieć, storage, media, collector oraz profile i resolver audio |
| `python3 tools/test-ci.py` | PASS: importer, bootstrap, rzeczywiste nagłówki starego obrazu, staging Recovery, limity i reguły cache |
| Składnia Pythona i `git diff --check` | PASS |
| Dziesięć wariantów Clang | Niewykonane: brak programu `clang`; centralna bramka raportuje je jako FAIL |
| Lokalny wariant mbedTLS | Niewykonany: brak środowiska developerskiego wymaganej wersji 2.28 |
| Nowy build ARM eMMC/Recovery, QEMU, fizyczny PD10 | Niewykonane lokalnie dla tej poprawki |

Pełne polecenie `tools/pd10-quality.py` zakończyło się kodem **1**, wyłącznie
z powodu dziesięciu niedostępnych wariantów Clang. Nie jest to pełny PASS.
Media testowano z istniejącymi bibliotekami JPEG/PNG/mpg123 i lokalnym
zestawem nagłówków. `test-ci.py` wykonano w pełnym roboczym drzewie,
uzupełnionym plikami historycznymi wcześniej zweryfikowanymi przez Git blob
SHA. Jego fixture buildera nie jest rzeczywistą kompilacją ARM.

Skrypt ma również własny tryb `--self-test`: nakłada rzeczywisty patch
w tymczasowym repozytorium, sprawdza sumy wszystkich czterech plików
i powtórne zastosowanie. Nie zastępuje testów firmware.

## Uruchomienie poprawki

W Termuxie:

```sh
bash ~/storage/downloads/Fix-Mtk-Spotify-CI-Termux.sh
```

Skrypt korzysta z istniejącego mechanizmu aktualizacji: rozpoznaje repo,
pobiera aktualny `origin/main`, tworzy osobny worktree i gałąź, nakłada
cztery pliki poprawki, tworzy commit, wysyła gałąź i otwiera draft PR.
GitHub uruchamia istniejące bramki Quality, QEMU, eMMC i Recovery.
Nie trzeba ponownie stosować wcześniejszej paczki audio.

Zachowane tryby: `--repo KATALOG`, `--local`, `--self-test` i `--extract KATALOG`.
Ponowne uruchomienie zachowuje stan aktualizacji i nie tworzy podwójnego
commita. Bezpośrednie scalanie i flashowanie nie są częścią tego skryptu.

## Stan bazowego CI a kandydat

Dla bazowego `68cbafd` GitHub zgłosił:

- [eMMC 49544118072](https://github.com/rocky57/Mtk/actions/runs/49544118072): success.
- [QEMU 49544117775](https://github.com/rocky57/Mtk/actions/runs/49544117775): success.
- [Quality 49544117748](https://github.com/rocky57/Mtk/actions/runs/49544117748): success.
- Recovery 49544117900: failure opisany wyżej.

Te wyniki dotyczą bazy, nie nowej poprawki. Kandydat wymaga nowych zielonych
przebiegów CI przed scaleniem. Testy statusów i udana kompilacja nie
potwierdzają słyszalnego dźwięku na fizycznym PD10.
