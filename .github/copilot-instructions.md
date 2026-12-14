# Mtk / PD10 — instrukcje dla GitHub Copilot

Pracuj w `rocky57/Mtk`: TabletOS Nano / Nano Home dla PD10
`yecon75_tb_ics`, MediaTek MT6575, ARMv7, docelowy Linux 5.19.
To osobne repozytorium od `rocky57/TabletOS`. Odpowiadaj użytkownikowi po polsku.

Przed implementacją przeczytaj
[`mtk-pd10-development`](skills/mtk-pd10-development/SKILL.md)
oraz instrukcje projektu w `docs/Mtk-PD10-instrukcje-projektu(1).txt`.
Stosuj obowiązujące `AGENTS.md`, jeżeli istnieją. Bieżące polecenie użytkownika
może określać nowszy zakres niż historyczne dokumenty.

## Źródła i ciągłość

- Rozwijaj `current/payload/`, a builder i CI w `tools/`,
  `current/wrapper.sh.in` i `.github/workflows/`.
  `history/` oraz `ports-archive/` służą do porównań z działającymi wersjami.
- Zacznij od stanu Git, zmian lokalnych i rewizji. Przeczytaj właściwy kod,
  testy oraz najnowsze dostępne logi. Nie wymagaj danych już dostępnych.
  Nie zakładaj dostępu do poprzednich czatów, prywatnych plików lub tabletu.
- Ustal osobno commit, `RUNTIME_REVISION`, nazwę wrappera i nazwę artefaktu.
  Starszy numer w nazwie obrazu albo raporcie nie określa całego stanu kodu.
- Wykonuj kompletne zmiany w uzgodnionym zakresie: kod, integracja,
  test regresji i aktualna dokumentacja. Sam plan albo placeholder nie kończy zadania.
  Nie rozszerzaj pojedynczej naprawy do portowania wszystkich podsystemów.

## Środowiska i testy

- Rozróżniaj host Termux/Android, host Linux/Manjaro, kontener ARM i tablet PD10.
  Skrypt aktualizacji uruchamiany na telefonie nie jest sterownikiem tabletu.
- W testach hosta używaj zapisywalnego katalogu tymczasowego, uwzględniając
  `TMPDIR`; nie zakładaj istnienia lub dostępności `/tmp`, `/usr/bin` ani `sudo`.
  Sprawdzaj także pliki tymczasowe tworzone przez programy C uruchamiane z Pythona.
- Dobieraj rzeczywiste testy z
  [mapy walidacji](skills/mtk-pd10-development/references/validation.md).
  Raportuj wykonane polecenia, wyniki, pominięcia i przyczyny.
  Test hosta, kompilacja ARM, emulacja QEMU i działanie na PD10 to osobne dowody.
- Zachowuj bramki walidacji. Nie usuwaj asercji, kontroli integralności ani
  zabezpieczeń zapisu tylko po to, aby uzyskać PASS. Gdy kontrakt się zmienia,
  zaktualizuj test i sprawdź zachowanie, w tym odrzucanie błędnych danych.
- Korzystaj z istniejącego Podmana, przypiętych źródeł, toolchainów oraz cache.
  `current/payload/rebuild.sh` jest elementem buildera, nie poleceniem testowym
  do uruchomienia w dowolnym katalogu. Zmiana samej dokumentacji nie wymaga
  pełnej kompilacji firmware.

## Dane, nośniki i publikacja

- Zachowuj mapowanie eMMC z EXT_CSD, tożsamość karty, ograniczenia zakresów,
  UUID i odczyt zwrotny. Adres scatter nie jest surowym adresem USER.
- Utrzymuj jednego właściciela SD: lokalne multimedia i USB mass storage
  muszą przekazywać sobie nośnik zgodnie z istniejącym protokołem.
  Przed eksportem USB zakończ lokalne operacje i odmontuj system plików;
  nie wykonuj lokalnych odczytów, benchmarku ani zapisów na nośniku oddanym PC.
- Zachowuj oryginalnego Androida, układ partycji, ograniczenie Recovery do
  6 291 456 bajtów oraz działające funkcje. Zmianę architektury buildera,
  struktury instalacji albo trybu obrazu uzgodnij, jeśli nie wynika już z zadania.
- Nie wykonuj automatycznego flashowania, formatowania ani eksperymentów
  na fizycznych urządzeniach. Testy hosta używają zwykłych plików testowych.
- Zachowuj niedokończone checkouty i możliwość wznowienia. Nie kasuj zmian
  użytkownika, nie wykonuj `reset --hard`, `clean -fd` ani force-push.
  Respektuj ustaloną gałąź i zakres publikacji; bez ustaleń przygotuj branch/PR.
- Publiczne repo nie może zawierać PIN-ów, haseł Wi-Fi, prywatnych URL kalendarza,
  kluczy, NVRAM urządzenia ani surowych prywatnych logów.
- Gdy zadanie obejmuje wydanie aktualizacji, dostarcz jeden samodzielny skrypt
  dla wskazanego hosta i wykorzystaj istniejący mechanizm budowy/pakowania.
  Podawaj dokładny commit i uczciwy zakres walidacji.
