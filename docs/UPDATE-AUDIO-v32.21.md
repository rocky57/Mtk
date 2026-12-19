# Audio v32.21 — lokalny alarm i reakcja klawiszy

## Zmiana

- Lokalne pole `volume` (1–70) jest przekazywane do komendy alarmu PCM. Wartość
  25 zachowuje dotychczasowy poziom bazowy; wyższe wartości podnoszą poziom
  tonu i MP3, a MP3 używa łagodnego ogranicznika szczytów, aby uniknąć
  przepełnienia próbek S16.
- Zmiana gainu aktywnego wzmacniacza ponawia zweryfikowaną sekwencję:
  wyłączenie, ustawienie obu kanałów i konfiguracji, ponowne włączenie.
  Nie zmieniono mapowania rejestrów MT6329. Błąd I²C nadal wyłącza wyjście
  najlepiej jak to możliwe i zatrzaskuje błąd sterownika.
- Powtórzenie przytrzymanego klawisza zmniejszono z 200 do 75 ms. Trwały zapis
  głośności działa w pojedynczym procesie potomnym; szybkie zmiany są
  koaleskowane do ostatniej wartości, a błąd zapisu trafia do statusu UI/logu.

## Zakres dowodów

Testy hostowe mogą potwierdzić skalowanie próbek, przekazanie argumentu alarmu,
politykę powtórzeń, nieblokujący zapis i kolejność operacji sterownika. Nie
potwierdzają głośności akustycznej, zachowania wzmacniacza ani opóźnienia
odczuwanego na PD10. Tego nie należy uznawać za sprawdzone bez krótkiego testu
na tablecie przy niskim poziomie początkowym i kontroli STOP/wyciszenia.

Rzeczywista rewizja runtime: `current/payload/runtime-version` = `v32.21`.
`current/snapshot.json` nadal opisuje starszy bazowy wrapper; jego nazwa
artefaktu nie jest numerem tej rewizji runtime.

## Walidacja hosta

- PASS: `python3 current/payload/media/test-pcm-io.py` — 41 grup produkcyjnej
  logiki PCM/MP3, w tym oba poziomy konfiguracji kompilacji.
- PASS: `python3 current/payload/native/test-audio-driver.py` — callback ALSA,
  kolejność wzmacniacza i awarie każdej transakcji I²C; atrapy hosta.
- PASS: `python3 current/payload/home/test-hardware-keys.py` — repeat,
  koaleskowany zapis asynchroniczny i widoczny błąd zapisu.
- PASS: `python3 current/payload/nanonet/test-net.py` w bramce GCC — alarm,
  przekazanie poziomu MP3/tonu, preempcja i istniejące testy HTTP.
- PASS: `python3 emulation/qemu/check-source.py` oraz
  `python3 emulation/qemu/tests/test-qtest-runner.py`; to preflight/fixture,
  nie uruchomienie QEMU.
- NIEPEŁNA bramka: `python3 tools/pd10-quality.py --compiler gcc` nie
  przechodzi wyłącznie `media/test-media.py`, bo brakuje pakietów developerskich
  `libjpeg` i `libmpg123`. Clang nie jest zainstalowany.
- Nie wykonano buildów ARM eMMC/Recovery ani testu na PD10. Głośność
  akustyczna i rzeczywista responsywność pozostają niepotwierdzone sprzętowo.
