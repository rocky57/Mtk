# Mtk — TabletOS Nano / PD10 (MT6575), v32.6

Port Linux 5.19 ARMv7 dla PD10 `yecon75_tb_ics`. Osobne repozytorium
`rocky57/Mtk`. Bieżące źródła są w `current/payload/`; starsze, rzeczywiście
otrzymane wersje zachowano w `history/`.

## Co zmienia v32.6

- **Nano Home v32.20:** ustawienia budzika są dostępne bezpośrednio na
  tablecie; panel web nadal zapisuje tę samą konfigurację. Szczegóły i granice
  walidacji: [NANO-HOME-v32.20.md](docs/NANO-HOME-v32.20.md).
- **Audio v32.21:** poziom budzika reguluje również lokalny ton i alarmowy
  MP3; klawisze głośności zapisują ustawienie poza synchroniczną ścieżką UI.
  Szczegóły i ograniczenia: [UPDATE-AUDIO-v32.21.md](docs/UPDATE-AUDIO-v32.21.md).
- **eMMC:** rozdziela adresy liniowe scatter, sektory stockowego Androida i
  surowy USER nowego hosta. Wylicza MBR/SYSTEM ze świeżego EXT_CSD, sprawdza
  oczekiwany MBR/EBR i superblok. Nie próbuje kolejnych stałych offsetów.
- **MMC recovery:** po CMD0 i ponownym wyborze tej samej karty odczytuje EXT_CSD,
  którego Linux 5.19 nie odczytuje ponownie w ścieżce `oldcard`. Stan USER i
  dozwolone komendy wynikają z rzeczywistej odpowiedzi karty.
- **eMMC/SD:** poprawia CMD7 R1b/DAT0, obsługę późnych błędów CRC/timeout oraz
  diagnostykę zakończenia transferu. Zachowuje ostrożne ustawienia eMMC;
  szersza magistrala i DMA eMMC nadal wymagają osobnej kwalifikacji.
- **MT6620:** dodaje ciągły serwis UART/STP z nadzorem procesu, poprawia stan
  cfg80211/connect i ścieżkę WPA/nl80211. Opcjonalny most STP/HCI do `/dev/vhci`
  jest rzeczywistym transportem pakietów, ale nie zawiera gotowego parowania BlueZ.
- **Sterowniki:** rejestr obejmuje każdy kompilowany/pakowany moduł i jego
  warunki funkcjonalnego sprawdzenia. Pasywny status rozdziela framebuffer,
  G2D 2D i brak potwierdzonego SGX531 3D.

Dokładne dowody, zakres zmian i ograniczenia:

| Raport | Zakres |
| --- | --- |
| [STORAGE-AUDIT-v32.6.md](docs/STORAGE-AUDIT-v32.6.md) | Wszystkie 11 dostępnych logów build/runtime, stock, adresy, reset, PIO/DMA i SD |
| [WIRELESS-AUDIT-v32.6.md](docs/WIRELESS-AUDIT-v32.6.md) | WMT, STP, cfg80211, WPA/DHCP i eksperymentalny HCI |
| [GPU-AUDIT-v32.6.md](docs/GPU-AUDIT-v32.6.md) | SGX531, DDK, ABI i granica między 2D a 3D |
| [DRIVER-STATUS-v32.6.md](docs/DRIVER-STATUS-v32.6.md) | Pełna mapa funkcji, dowodów i brakujących portów |
| [VALIDATION-v32.6.md](docs/VALIDATION-v32.6.md) | Wykonane testy lokalne i niewykonane testy docelowe |

## GitHub Actions i cache

Oba workflow uruchamiają się przy pushu do `main`; można je również wywołać
ręcznie w Actions. Flashowanie pozostaje osobną czynnością użytkownika.

| Workflow | Wynik po udanym buildzie |
| --- | --- |
| **PD10 eMMC (BOOTIMG + SYSTEM)** | `boot-pd10-nano-v32.6-EXPERIMENTAL.img` i `system-pd10-nano-v32.6.img` |
| **PD10 Recovery (one IMG)**, `profile: current` | `recovery-pd10-nano-v32.6-home-EXPERIMENTAL.img`, jeden samodzielny obraz RAM |
| Recovery, `profile: baseline` | Starszy obraz HOME CPU v30.11, bez nowych sterowników v32.6 |

Recovery nie wymaga SYSTEM i nie udziela uprawnień do zapisu stanu na eMMC.
Packer sprawdza oryginalny nagłówek MTK oraz limit **6 291 456 B**. Pełnego
Recovery v32.6 nie skompilowano tutaj dla ARM: dopasowanie do limitu nie jest
potwierdzone. Build odrzuci za duży obraz; dowodem dopasowania będzie
`image-size-report.txt`. Artefakt flash Recovery zawiera tylko jeden IMG;
instrukcja i sumy kontrolne są osobnym artefaktem. GitHub pobiera artefakty w ZIP.

Cache jest włączony: oryginalny toolchain Podman, toolchainy media/WLAN,
niezmienna baza v30.11 i osobne przyrostowe drzewa eMMC/Recovery. Poprzednie
zgodne cache są odtwarzane, a przydatny stan kompilacji zachowywany także po
błędzie pakowania. Zmiana kodu bieżącego sterownika nie przebudowuje celowo całej
bazy. Pierwsze uruchomienie lub brak cache oznacza pełny build.

W obu workflow ręczne pole **bluetooth** domyślnie jest wyłączone. Włącza
`PD10_BT_ENABLE=1`: ciągły most HCI wymagający weryfikacji na tablecie, bez UI
parowania i bez obietnicy obsługi profili audio. W profilu `baseline` budowany
jest wyłącznie historyczny obraz; nowe opcje nie dodają mu współczesnego radia.

## Build lokalny

Z repozytorium można odtworzyć samodzielny skrypt Manjaro:

```bash
python3 tools/repack.py current --public
bash dist/Patch-PD10-v32.6-unified-Manjaro.sh --self-test
bash dist/Patch-PD10-v32.6-unified-Manjaro.sh /sciezka/do/ukonczonej-bazy-v30.11
```

Gotowy załączony `Patch-PD10-v32.6-unified-Manjaro.sh` zawiera ten sam payload;
można uruchomić go bez ręcznego rozpakowywania. Wyszukuje istniejącą bazę,
używa lokalnego cache i nie prosi o ponowne połączenie z Androidem.
Domyślnie buduje eMMC. Jeden Recovery:

```bash
PD10_IMAGE_MODE=recovery bash Patch-PD10-v32.6-unified-Manjaro.sh
```

Opcjonalny HCI: dodaj `PD10_BT_ENABLE=1`. Nie łącz tej opcji z historycznym
jednorazowym testem `PD10_WMT_BT_TEST=1`.

Zimny build od zera używa tych samych kroków co CI, jako zwykły użytkownik z
Podmanem i wymaganymi narzędziami hosta:

```bash
bash tools/ci-prepare.sh
bash tools/ci-images.sh
bash tools/ci-bootstrap.sh
bash tools/ci-build.sh
# Albo:
bash tools/ci-recovery.sh
```

`--recover` kończy pakowanie wyłącznie kandydata v32.6. Stary `--repair-boot`
nie potrafi wstawić poprawionego hosta MMC do wcześniej skompilowanego kernela,
więc w aktualnym skrypcie jest odrzucany z wyjaśnieniem. Jego oryginały pozostają
w historii. Nie należy przenosić dawnych stałych adresów do nowego stage0.

## Faktyczny stan sprzętu

Testy regresji kodu i pakowania przechodzą lokalnie. **Nie wykonano tutaj
nowego builda ARM 5.19 ani uruchomienia v32.6 na PD10.** Stary udany build
modułu WLAN nie oznacza potwierdzonego WPA2/IP; dostarczone logi nie pokazują
udanego parowania Bluetooth ani renderowania SGX.

Odczyt SD/FAT i testy G2D COPY/BLEND mają dowody w wcześniejszych logach.
CRC eMMC przy większej szerokości/DMA pozostaje nierozstrzygnięte. SGX531
wymaga portu Services/SoC glue i zgodnych bibliotek EGL/GLES; samo G2D,
`insmod` lub obecność bibliotek nie jest dowodem 3D. Dostępne capture audio
nie zawierają aktywnego DL1, więc domyślny build używa diagnostyki audio.
Kamery, M4U/multimedia, pełny PMIC/fuel gauge i zarządzanie energią mają
jawnie opisane braki w rejestrze sterowników.

Instrukcja wynikowego obrazu opisuje wybór partycji według oryginalnego
scatter. **Adres liniowy scatter nie jest surowym adresem USER.** Nie używaj
Format All; sprawdź wygenerowane sumy i odczyt zwrotny zapisanej partycji.

## Źródła i import

- `current/`: edytowalny kod v32.6 i wrapper.
- `history/`: 49 zachowanych historycznych snapshotów; to odzyskane źródła,
  a nie odtworzona z pamięci historia commitów.
- `ports-archive/`: źródła wcześniejszych dostępnych archiwów.
- `build-assets/`: wymagane firmware/config MT6620 i szablon obrazu z hashami.
- `tools/`: repack, Actions/cache i walidacja.
- `docs/`: audyty, inwentarz i instrukcje projektu.

ZIP towarzyszący zachowuje także oryginalne skrypty, pełne wcześniejsze ZIP-y,
logi i dane stock w osobnym `private/`. Skrypt Termux publikuje tylko `repo/`,
a pozostałą część przenosi do `~/Mtk-backups/`. Tworzy publiczne `rocky57/Mtk`
lub aktualizuje istniejące `main`; zachowuje historię i nie używa force-push.

Pełne drzewa upstream są pobierane podczas builda w przypiętych rewizjach:

- kernel `arzam16/linux-mt6577@9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce`;
- MT6620 `MediaTek-Connectivity/mt6620@ebc1b2bf704c79438b277c673d411fc6258be6a6`.

Nie są dublowane w ZIP-ie. Zachowano oryginalne noty licencyjne; pochodzenie
pięciu plików firmware/config i ograniczenia ustalenia ich praw redystrybucji
opisuje `build-assets/README.md`. Device-specific NVRAM, klucze i surowe logi
pozostają poza automatycznym pushem. Dokładne dostępne i brakujące archiwa:
`docs/inventory.tsv` oraz `docs/IMPORT-STATUS.md`.
