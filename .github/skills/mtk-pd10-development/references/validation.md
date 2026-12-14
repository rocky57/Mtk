# Walidacja zmian w Mtk / PD10

## Spis treści

- [Zasady wyboru](#zasady-wyboru)
- [Szybkie kontrole](#szybkie-kontrole)
- [Testy według podsystemu](#testy-według-podsystemu)
- [Pakowanie i build ARM](#pakowanie-i-build-arm)
- [QEMU](#qemu)
- [Termux](#termux)
- [Raport](#raport)

Polecenia odnoszą się do katalogu głównego repozytorium i zostały odczytane
ze źródeł na bazie `dd81dea2946f86de0695d1d9f03ccc94d87c079a`.
Ten wykaz nie jest raportem wykonania testów. Sprawdź aktualne pliki przed
użyciem, zwłaszcza argumenty, zależności i skutki uboczne.

## Zasady wyboru

Dobieraj testy do zmienionego kontraktu. Hostowe testy C/Python, rzeczywiste
qtesty, kompilacja ARM, pakowanie i obserwacja na fizycznym PD10 potwierdzają
różne rzeczy. Nie zastępuj jednej wymaganej bramki inną.

Czytaj zakończenie testu oraz kod wyjścia. Nie uznawaj braku narzędzia,
niedozwolonych socketów, SKIP, BLOCKED albo częściowego PASS za pełny sukces.
Nie uruchamiaj produkcyjnego `init`, skryptów przechwytywania ze sprzętu,
aktualizatorów publikujących do GitHub ani samego `rebuild.sh` w celu
„odkrywania testów”.

## Szybkie kontrole

Dla zmian shella wybierz odpowiedni interpreter:

```bash
bash -n current/wrapper.sh.in
bash -n current/payload/rebuild.sh
sh -n current/payload/init
sh -n current/payload/emmc/init
sh -n current/payload/usb-storage.sh
sh -n current/payload/media-worker.sh
git diff --check
git diff --cached --check
```

Składnia sprawdzona przez hostowy `sh` nie potwierdza wszystkich zachowań
BusyBox na urządzeniu. Dla zmiany używającej specyficznego rozszerzenia
sprawdź docelowy interpreter.

Dla buildera, wrappera, workflow lub pakowania:

```bash
PYTHONDONTWRITEBYTECODE=1 python3 tools/test-ci.py
```

Wymaga pełnego repo, zasobów `build-assets/`, historii potrzebnej do
bootstrapu, Pythona 3, Git, Bash i narzędzi hosta używanych w testach.
Wykonuje również `tools/test-import.py` i `tools/test-bootstrap.py`;
uruchamiaj je osobno do zawężenia awarii, nie dla mnożenia tych samych kontroli.
Test używa tymczasowych repozytoriów, syntetycznych plików i atrap Podmana.
Sprawdza m.in. integralność zasobów, staging Recovery, limity i routing CI.
Nie wykonuje rzeczywistej kompilacji ARM ani builda kontenera.

Dla samych dokumentów/skilli sprawdź format YAML, obecność referencji,
prawidłowość ścieżek i zgodność poleceń z kodem. Nie uruchamiaj pełnego
firmware CI tylko z powodu poprawki Markdown.

## Testy według podsystemu

Poniższe polecenia są punktami wejścia; wybierz właściwy zestaw,
po przeczytaniu samych testów i wymagań aktualnego workflow.

| Zmiana | Polecenia hosta |
| --- | --- |
| Stage0, layout i kontrakt eMMC | `python3 current/payload/emmc/test-emmc.py`; `python3 current/payload/emmc/test-log-regression.py`; `python3 current/payload/emmc/test-extract-mode.py` |
| MSDC/SDIO, eMMC/SD i własność nośników | `python3 current/payload/storage/test-msdc-protocol.py`; `python3 current/payload/storage/test-storage.py` |
| Recovery i format obrazu | `python3 current/payload/image/test-image.py`; `python3 current/payload/image/test-recovery-mode.py`; `python3 tools/test-ci.py` |
| Cache i publikacja wyników builda | `python3 current/payload/cache/test-cache.py`; `python3 tools/test-ci.py` |
| Port MT6620 i connect/TX/klucze | `python3 current/payload/network/mt6620/test-port.py`; `test-connect.py`; `test-tx-buffer.py`; `test-keys.py` w tym samym katalogu, każde przez `python3` |
| Serwis Wi-Fi i konfiguracja kernela | `python3 current/payload/network/test-network.py`; `test-kconfig.py`; `test-wlan-toolchain.py` w tym samym katalogu, każde przez `python3` |
| Rzeczywisty parser konfiguracji WPA | `python3 current/payload/network/test-wpa-config.py --source "$mtk_wpa_source"`; wymaga przygotowanego drzewa opisanego poniżej |
| STP i diagnostyka runtime | `python3 current/payload/radio/test-stp-runtime.py`; `test-failure-snapshot.py`; `test-live-diagnostics.py` w tym samym katalogu, każde przez `python3` |
| WMT z binarnym firmware | `PD10_TEST_FIRMWARE="$mtk_firmware_dir" python3 current/payload/radio/test-wmt.py`; wymagania katalogu opisano poniżej |
| Panel LAN, HTTP, kalendarz i Cast | `python3 current/payload/nanonet/test-net.py` |
| Media i PCM | `python3 current/payload/media/test-media.py`; `python3 current/payload/media/test-pcm-io.py` |
| Profil audio | `python3 current/payload/native/test-audio-profile.py`; `python3 current/payload/native/test-resolve-audio.py` |
| Rejestr sterowników | `python3 current/payload/gpu/check-driver-manifest.py`; `python3 current/payload/gpu/test-driver-status.py` |
| Integracja payloadu z odtworzonymi zasobami | `bash dist/<nazwa-z-snapshot.json> --self-test` po repack; wrapper uruchamia m.in. `test.py` z własnego, kompletnego payloadu |

### Zależności i zakres dowodów

- `emmc/test-emmc.py` kompiluje i uruchamia hostowe `stage.c`,
  `test-layout.c`, `test-stage-layout.c` i `test-write-policy.c`.
  Potrzebuje działającego `cc`, nagłówków hosta i katalogu tymczasowego.
  Korzysta ze zwykłych, także rzadkich plików. Nie podawaj mu fizycznego eMMC.
- Pełna część testu z rzeczywistymi SquashFS/ext4 wymaga
  `mksquashfs`, `unsquashfs`, `mke2fs` i `e2fsck`.
  Jeśli test ją pomija, raportuj osobno wykonane testy syntetyczne
  i niewykonane testy narzędzi systemów plików.
- Samo `current/payload/stock-firmware/` w sprawdzonej bazie zawiera
  manifest, a nie wszystkie binaria. `test.py` uruchamia `gen-fw.py`
  i wymaga m.in. `WIFI_RAM_CODE`; wykonuj go w odtworzonym payloadzie
  przez wygenerowany wrapper `--self-test`, nie na niekompletnym drzewie.
  Dla `test-wmt.py` ustaw `mtk_firmware_dir` na istniejący katalog
  z właściwymi `mt6620_patch_e3_hdr.bin` i `mt6620_patch_e6_hdr.bin`,
  zweryfikowanymi względem manifestu. `PD10_TEST_FIRMWARE` przekazuje
  ten katalog do testu. Zasoby są mapowane z `build-assets/` przez
  `current/snapshot.json`; nie zastępuj ich dowolnymi plikami ani atrapą
  firmware. Odtworzenie zasobów zapewnia istniejący repack/wrapper.
- Testy C zależą od kompilatora i wymaganych nagłówków/bibliotek.
  Sprawdź listy pakietów w workflow oraz komendy kompilacji wewnątrz testu.
  Nie kopiuj `apt-get` do Termuxa lub Manjaro.
- `network/mt6620/test-port.py` wymaga również `nm`.
  `image/test-image.py` używa `xz` z filtrem `--arm` i modułu Python `lzma`.
  `radio/test-wmt.py` korzysta z PTY, a `test-stp-runtime.py` z socketpair.
  Ograniczenia tych mechanizmów w środowisku testowym raportuj jako blokadę.
- Przed testem parsera WPA ustaw `mtk_wpa_source` na rzeczywisty katalog
  `wpa_supplicant` w przygotowanych źródłach upstream, z `Makefile`,
  `config.c`, `config_file.c` i produkcyjnym `.config` zawierającym
  `CONFIG_NO_CONFIG_WRITE=y`. Sam checkout Mtk tego drzewa nie zawiera.
  Test buduje natywny parser przez `make` w tymczasowej kopii źródeł,
  z kompilatorem `HOSTCC` lub `cc`. Nie wymaga radia ani roota;
  nie uruchamiaj go bez wymaganego `--source` i zależności toolchaina.
- Nanonet uruchamia prawdziwe sockety HTTP i testowego odbiorcę TLS.
  Domyślny hostowy wariant używa OpenSSL. W CI używany jest również
  `NANO_TEST_TLS=mbedtls python3 current/payload/nanonet/test-net.py`
  z biblioteką deweloperską mbedTLS. Test odbiorcy nie potwierdza
  zgodności z fizycznym Chromecastem ani działania radia Wi-Fi.
- Testy mediów i programów C mają zależności multimedialne opisane
  w workflow. PASS dekodera nie potwierdza analogowego toru audio.
- Sprawdzenia tekstu w plikach mogą potwierdzać integrację, lecz dla zmiany
  zachowania powinny towarzyszyć wykonaniu produkcyjnej logiki.

## Pakowanie i build ARM

### Odtworzenie samodzielnego wrappera Manjaro

Nazwa wynika z `current/snapshot.json`; nie zakładaj numeru wersji:

```bash
python3 tools/repack.py current --public
```

Polecenie weryfikuje zasoby i zapisuje wrapper w `dist/`.
Odmawia nadpisania istniejącego pliku. Zachowaj wcześniejszy artefakt
albo wybierz nową ścieżkę przez `--output`; nie kasuj go w ciemno.

Na właściwie przygotowanym hoście można uruchomić
`bash dist/<nazwa-z-snapshot.json> --self-test`.
To test osadzonego payloadu i hosta. Zwykłe uruchomienie wrappera
bez tej opcji uruchamia budowanie i może modyfikować cache/wyniki.

### Istniejący builder produkcyjny

Źródłem prawdy o zależnościach i kolejności są:

- `.github/workflows/build-pd10.yml` — BOOTIMG + SYSTEM;
- `.github/workflows/build-recovery.yml` — pojedynczy Recovery;
- `tools/ci-prepare.sh`, `ci-images.sh`, `ci-bootstrap.sh`,
  `ci-build.sh`, `ci-recovery.sh`.

Na przygotowanym hoście Linux z Podmanem kolejność zimnego builda jest taka:

```bash
bash tools/ci-prepare.sh
bash tools/ci-images.sh
bash tools/ci-bootstrap.sh
```

Następnie wybierz **jedną właściwą ścieżkę**:
`bash tools/ci-build.sh` dla eMMC albo
`PD10_RECOVERY_PROFILE=current bash tools/ci-recovery.sh` dla Recovery.
Pełna ścieżka wymaga sieci lub już pobranych źródeł/obrazów,
toolchaina ARM, miejsca i czasu. Do wznowienia wykorzystaj istniejący stan;
nie zaczynaj ponownie od zimnego builda bez konkretnego powodu.

`MTK_CI_ROOT` wskazuje dedykowany katalog roboczy;
domyślnie to `$HOME/.cache/mtk-pd10-ci`. Narzędzia aktualizują pliki w tym
katalogu i staging artefaktów. `current/payload/rebuild.sh` wykonuje zadania
wewnątrz kontenera z przygotowanym `/work`; nie uruchamiaj go bezpośrednio
na zwykłym hoście jako testu.

Wynik Recovery musi przejść kontrolę formatu, sum i limitu 6 291 456 bajtów.
Profil `baseline` oznacza starszy v30.11, a nie rozwiązanie błędu
aktualnego obrazu. Nie publikuj go jako nowego buildu.
Oceniaj CI dla konkretnego `head_sha`; poprzedni zielony run
nie waliduje zmienionego kodu.

## QEMU

Szybkie kontrole źródeł i modeli, dobierane do zmiany:

```bash
python3 emulation/qemu/check-source.py
python3 emulation/qemu/tests/test-gpt-host.py
python3 emulation/qemu/tests/test-msdc-host.py
python3 emulation/qemu/tests/test-msdc-host.py --sdio
python3 emulation/qemu/tests/test-mt6620-host.py
python3 emulation/qemu/tests/test-wifi-vendor.py
python3 emulation/qemu/tests/test-wifi-scenarios-host.py
python3 emulation/qemu/tests/test-qtest-runner.py
```

Testy modeli wymagają kompilatora hosta. Nie uruchamiają QEMU ani kernela ARM.
`check-source.py` sprawdza składnię, strukturę i syntetyczne media;
nie potwierdza startu gościa. `test-qtest-runner.py` korzysta z AF_UNIX:
zablokowane sockety mogą dać BLOCKED i kod 2.

Prawdziwe qtesty wymagają QEMU z maszyną `mt6575-pd10` z
`build-qemu.sh`; boot gościa wymaga też wyniku `build-kernel.sh`,
syntetycznych mediów z `make-media.py` i `run-linux.py`.
Użyj dokładnej sekwencji w `emulation/qemu/README.md` oraz
`.github/workflows/qemu-pd10.yml`, zachowując istniejący cache.

Workflow sprawdza normalny boot oraz osobne scenariusze:
`--sd-stop-range`, `--expect-wifi-failure ownership-timeout`
i `--expect-wifi-failure fw-no-ready`.
Oczekiwany błąd musi mieć właściwą diagnozę; dowolna awaria nie oznacza PASS.
Nie zastępuj `qtest-wifi.py` hostowym testem scenariuszy.

Laboratorium używa modeli, własnego DT i części produkcyjnych sterowników.
Nie jest pełną emulacją obrazu Recovery ani radia MT6620,
PMIC, SGX531 czy fizycznego toru audio.

## Termux

Dla zmian przenośności sprawdzaj rzeczywiste zachowanie helperów,
a nie tylko wartość zmiennej środowiskowej.

1. Użyj zapisywalnego `TMPDIR` i sprawdź, czy programy potomne
   faktycznie tworzą w nim pliki.
2. Odtwórz scenariusz niedostępnego `/tmp` w odizolowanym środowisku
   albo przez bezpieczne wymuszenie błędu właściwej operacji w teście.
   Nie zmieniaj globalnych uprawnień hosta.
3. Uruchom odpowiedni test przed i po poprawce. Sprawdź czytelny błąd
   dla niedostępnego katalogu; nie odrzucaj walidacji eMMC.
4. Sprawdź składnię i tryby updatera oraz wznowienie po przerwaniu.
   Updater może modyfikować checkout, commitować i wykonywać push.
   Nie uruchamiaj domyślnego trybu jedynie jako testu.
5. Lokalny test na Linuxie z ustawionym `TMPDIR` opisuj jako test na Linuxie.
   Bez uruchomienia na Androidzie/Termuxie nie deklaruj testu na telefonie.

## Raport

Dla każdej istotnej bramki podaj: polecenie, środowisko, rewizję,
PASS / FAIL / SKIP / BLOCKED / NOT RUN i znaczenie wyniku.
Wyraźnie oddziel build ARM od hostowych testów oraz od obserwacji użytkownika
na fizycznym PD10. Zachowaj potrzebny log, nie publikując sekretów.
