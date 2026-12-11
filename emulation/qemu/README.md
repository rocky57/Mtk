# PD10 / MT6575 — własna maszyna QEMU, prototyp r2

Maszyna `mt6575-pd10` jest implementacją w C dla przypiętego QEMU 10.1.0.
Jej cel to uruchamianie laboratoryjnego wariantu naszego kernela 5.19-rc4
i sprawdzanie logiki istniejących sterowników PIO SD/eMMC.

**r2 usuwa potwierdzony błąd inicjalizacji RAM z pierwszego buildu:**
w `pd10.c` brakowało deklaracji `get_system_memory()`. Kompilator potraktował
wskaźnik jako `int`, a poprzedni build dopuścił te ostrzeżenia. Dodano
właściwy nagłówek `system/address-spaces.h` oraz błędy kompilacji dla
brakujących deklaracji i niezgodnych konwersji wskaźników. Runner czeka
również na odpowiedź QMP przed pierwszą operacją qtest.

Pierwszy [QEMU laboratory #1](https://github.com/rocky57/Mtk/actions/runs/48733418637),
commit `4e4e90ab27cbff554a0bb32a14c8d54547c9e0a7`, zakończył się zerwaniem
połączenia przy pierwszym zapisie RAM. **Pełny qtest i boot po poprawce r2
wymagają ponownego wykonania Actions; nie są jeszcze potwierdzone.**
[Analiza błędu i granice weryfikacji](QEMU-CRASH-r2.md).
Brak tu pełnej specyfikacji
krzemu MT6575; implementacja korzysta z konkretnych źródeł i kontraktów
odczytanych z naszych sterowników. Wynik modelu nie dowodzi działania na PD10.

## Co jest zaimplementowane

| Blok | Implementacja i adres |
|---|---|
| CPU | Model QEMU Cortex-A9, jeden rdzeń |
| RAM | 480 MiB od `0x01600000`, zgodnie z naszym dekompresorem kernela |
| SCU/GIC | Model QEMU `a9mpcore_priv` od `0xc000a000`; CPU interface `+0x100`, distributor `+0x1000` |
| SYSIRQ | Własny model polaryzacji 128 wejść, `0xc0009050` |
| GPT | Własne GPT1/GPT2: clockevent, clocksource, porównanie, IRQ i W1C; `0xc1002000`, SPI57 |
| UART3 | Istniejący model 16550 + rejestry rozszerzeń MTK; `0xc100c000`, SPI54 |
| L2 | Istniejący model QEMU `l2x0`, `0xc000e000`; laboratoryjny kernel nie włącza L2 |
| MSDC0/eMMC | Własny kontroler PIO i syntetyczna karta, `0xc1220000`, SPI44 |
| MSDC1/SDHC | Własny kontroler PIO i syntetyczna karta, `0xc1230000`, SPI45 |

Model MSDC obsługuje inicjalizację karty, CID/CSD/EXT_CSD, single/multiblock
PIO, jawny CMD12, CMD13, W1C i maskowanie przerwań. FIFO ma 128 bajtów,
uzupełnianych zdarzeniami czasu wirtualnego. Zakończenie po stronie karty
może poprzedzić opróżnienie FIFO. R1b ma osobny stan busy. Reset kontrolera
nie udaje resetu karty.

Zapisy PIO są realizowane tylko na zapisywalnym backendzie; błąd zapisu lub
flush nie staje się sukcesem. Oba testowe media podłączamy domyślnie jako
read-only. DMA, CMD52/53 i inne niezaimplementowane operacje nie dostają
fikcyjnego zakończenia transferu.

**Nie ma modeli MT6620 Wi-Fi/Bluetooth, SGX/3D, ekranu, USB, PMIC, PLL,
boot ROM, preloadera ani pełnego zasilania/suspend.** Nie jest to emulator
całego tabletu, Androida ani produkcyjnego pliku Recovery 1:1.

## Actions i cache

Workflow: **PD10 QEMU laboratory**, plik `.github/workflows/qemu-pd10.yml`.
Uruchamia się ręcznie oraz po zmianach laboratorium i obu sterowników.

Kolejność:

1. Weryfikacja pakietu i testy rzeczywistego kodu C modeli na hoście.
2. Kompilacja przypiętego QEMU z naszymi pięcioma plikami C.
3. Testy modeli przez prawdziwy protokół qtest zbudowanego emulatora.
4. Cross-build przypiętego Linuksa i statycznego PID1 w C.
5. Start jądra pod TCG. PID1 sprawdza binding sterowników, geometrię eMMC,
   upływ czasu oraz każdy bajt odczytów SD/eMMC przy LBA0 i LBA7936.

Samo wyświetlenie promptu lub jednego napisu PASS nie wystarcza. Runner
odrzuca niekompletny zestaw wyników, przedwczesny końcowy PASS, timeout,
panic i Oops. Pliki binarne publikuje dopiero po przejściu wszystkich etapów.
Logi są publikowane również po błędzie, jako `PD10-QEMU-logs-...`.

Kompilacja QEMU wymusza `-Werror=implicit-function-declaration`,
`-Werror=int-conversion` i `-Werror=incompatible-pointer-types`.
Dotyczą one wszystkich kompilowanych plików C. Pozostałe ostrzeżenia
korzystają z normalnej polityki release przypiętego QEMU.

Cache jest włączony: wspólny ccache oraz cache źródeł/builda QEMU dobrany
do dokładnego hasha nakładki. Nie odtwarzamy starego emulatora jako wyniku
nowego kodu. Skrypty nadal sprawdzają przypięty commit i obecność maszyny.
Poprawka CI zapisuje ukończony build QEMU przed qtest, a ccache także po
błędzie późniejszego testu. Anulowany job nie zapisuje ccache. Klucz ccache
zawiera identyfikator uruchomienia i próby, aby kolejne próby mogły zachować
nowszy stan. Zapis cache nie jest potwierdzeniem poprawności modelu ani bootu;
publikacja binariów nadal wymaga przejścia testów urządzeń i gościa.
Artefakt emulatora z Actions jest przeznaczony dla hosta Linux x86_64
(runner Ubuntu 24.04), nie bezpośrednio dla Androida/Termuksa.

Jeżeli qtest zawiedzie, pobierz artefakt `PD10-QEMU-logs-N` z tego samego
uruchomienia. Zawiera `qtest.log`, logi procesów w `qtest/` oraz
`qtest/qtest-results.json`. Runner zachowuje polecenie startowe emulatora
i dopisuje błąd całego zestawu również przy awarii przed pierwszym testem.
EOF, timeout i odpowiedź błędu obejmują ostatnie polecenie qtest, stan procesu
i końcówkę jego logu. Testy `test-qtest-runner.py` sprawdzają wyłącznie tę
obsługę błędów za pomocą procesów testowych; nie zastępują prawdziwego qtest.

Gotowość maszyny jest ustalana przez osobny kanał QMP: greeting,
`qmp_capabilities`, następnie odpowiedź `query-status`. Samo przyjęcie
połączenia qtest nie oznacza zakończenia inicjalizacji płyty. Przed
zakończeniem tego handshake runner nie wysyła poleceń MMIO.

## Uruchomienie na komputerze z Ubuntu 24.04

W katalogu repozytorium:

```bash
sudo apt-get update
sudo apt-get install -y build-essential git python3 python3-venv ninja-build pkg-config libglib2.0-dev libpixman-1-dev zlib1g-dev libfdt-dev gcc-arm-linux-gnueabihf libc6-dev-armhf-cross bison flex bc libelf-dev libssl-dev device-tree-compiler ccache

export CCACHE_DIR="$HOME/.cache/pd10-qemu-ccache"
export CCACHE_MAXSIZE=2G
export JOBS=4
lab_dir="$HOME/.cache/pd10-qemu-r2"

bash emulation/qemu/build-qemu.sh "$lab_dir"
python3 emulation/qemu/tests/qtest-pd10.py --qemu "$lab_dir/out/qemu-system-arm" --out "$lab_dir/logs/qtest"
bash emulation/qemu/build-kernel.sh "$lab_dir/linux"

media_dir=$(mktemp -d "$HOME/pd10-media-XXXXXXXX")
python3 emulation/qemu/make-media.py "$media_dir"
python3 emulation/qemu/run-linux.py \
  --qemu "$lab_dir/out/qemu-system-arm" \
  --kernel-dir "$lab_dir/linux/out" \
  --emmc "$media_dir/emmc-user.raw" --sd "$media_dir/sd.raw" \
  --log "$lab_dir/logs/linux-boot.log" --timeout 180
```

Produkcja kernela używa niezmienionych `current/payload/module/pd10-extra-mmc.c`
i `pd10-msdc-pio.c`. Build zapisuje SHA-256 ich wejściowych źródeł. Lab DT
dostarcza jawne fixed-clock i fixed-regulator, zastępując nieemulowane
zasilanie i zegary. Produkcyjne źródła i obrazy pozostają osobnym buildem.
Raw `zImage` nie ma appended DTB: `-dtb` wskazuje laboratoryjny DT.
Jedyny port szeregowy dostaje w tym kernelu `ttyS0`, chociaż blok sprzętowy
pozostaje UART3. PID1 nie wymaga BusyBox.

QEMU może też wystartować z `-s -S`, aby debugger GDB zatrzymał CPU przed
startem. Użyj `vmlinux` z tego samego builda. To narzędzie do badania kernela
i kolejności operacji MMIO; model nie odwzorowuje czasów elektrycznych karty.

## Media: jednoznaczna adresacja

Generator tworzy nowe, syntetyczne pliki sparse i odmawia nadpisania plików.
eMMC USER ma dokładnie 7 634 944 sektory po 512 B; SD ma 64 MiB.
Backend zawiera **wyłącznie USER**: LBA7936 jest przy `7936*512 = 0x3e0000`.
Nie należy dodawać prefiksu BOOT0/BOOT1/RPMB ani przesunięcia ze scatter.

EXT_CSD podaje rev5, boot po 1 MiB i RPMB 128 KiB, ale dostęp do tych
partycji nie jest implementowany. CID jest jawnie syntetyczny (`PD10EM`
lub `PD10S`). Model nie podszywa się pod fizyczną kartę, aby przejść kontrolę
tożsamości zezwalającą na zapis produkcyjnego eMMC.

## Kontrolowane błędy

Wybór przez `-global pd10-msdc.fault=NAZWA` dotyczy obu kontrolerów.
Wartość domyślna to `none`.

| Wartość | Kontrakt testu |
|---|---|
| `cmd-timeout` | Pierwszy CMD17/18 kończy się timeoutem komendy |
| `read-crc` | DATCRC pojawia się przy ostatnim odczycie FIFO, test późnego błędu |
| `short-read` | Dostępna jest połowa danych, zgłoszone XFER nie oznacza pełnego bufora |
| `cmd12-busy` | Po pierwszym CMD12 karta pozostaje busy aż do CMD0 |
| `clock-timeout` | Nie pojawia się CKSTB |

Zdarzenia transferu mają testowe opóźnienie 1 µs, a zwykłe busy 50 µs.
Nie są to zmierzone parametry MT6575. Błędy jednorazowe nie są ponownie
uzbrajane przez reset samego kontrolera. Pozwala to odróżniać recovery hosta
od ponownej inicjalizacji karty.

## Weryfikacja wykonana przy przygotowaniu

- 9 grup testów rzeczywistego C GPT/SYSIRQ — PASS.
- 9 grup testów rzeczywistego C MSDC — PASS, w tym odczyt/zapis pliku,
  granice, IRQ/W1C, błędy backendu, timeout/CRC/krótki transfer/busy.
- MSDC AddressSanitizer + UndefinedBehaviorSanitizer — PASS;
  lokalny LeakSanitizer wyłączony, ponieważ środowisko jest pod ptrace.
- Kontrola składni Pythona/Basha, hostowa kompilacja składni PID1 oraz
  geometria i ochrona przed nadpisaniem mediów — PASS.
- Testy sterowania runnerem wykorzystują osobne sztuczne procesy;
  ich wyniku nie wolno utożsamiać ze startem Linuksa.
- Pierwszy build QEMU w Actions — **zlinkowany z błędnymi ostrzeżeniami ABI**.
  Krok prawdziwego qtest — **FAIL przy pierwszej operacji RAM**.
  Szczegółowy log ujawnił brak deklaracji `get_system_memory()` w `pd10.c`.
- Cross-build laboratoryjnego kernela ARM i boot — **pominięte po błędzie
  qtest**. Nie ma jeszcze potwierdzonego startu Linuksa w tej maszynie.
- r2 poprawia nagłówek, odrzuca ten rodzaj błędu podczas kompilacji i dodaje
  barierę gotowości QMP. Zachowuje poprawki cache i raportowania błędów.
- Izolowana reprodukcja ABI na hoście potwierdza błąd bez prototypu,
  poprawny wynik z prototypem i odrzucenie błędnego wariantu przez nowe
  flagi. Nie jest to wykonanie całej maszyny QEMU.
- Lokalne sprawdzenia parsera QMP oraz trzy kontrole negocjacji przez
  procesy/potoki — PASS. Jedenaście testów runnera z gniazdami Unix — **BLOCKED**,
  ponieważ środowisko odmawia `socket(AF_UNIX)`. Zestaw zwraca kod 2,
  bez zaliczenia testów; workflow wymaga ich wykonania przed buildem.

Hostowe adaptery testowe zastępują wyłącznie otoczenie QEMU (QOM, timer,
backend plikowy). Kompilują te same pliki modeli C, lecz nie potwierdzają
zgodności całego API QEMU ani routingu IRQ w działającej maszynie. Do tego
służą oddzielne qtest i boot, których nie zastępujemy wynikiem z adapterów.

## Źródła i przypięcia

- [QEMU v10.1.0, commit f8b2f64e](https://github.com/qemu/qemu/tree/f8b2f64e2336a28bf0d50b6ef8a7d8c013e9bcf3).
- [Linux MT6577 5.19-rc4, commit 9f81a055](https://github.com/arzam16/linux-mt6577/tree/9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce).
- [Mapa DT i IRQ tej wersji](https://github.com/arzam16/linux-mt6577/blob/9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce/arch/arm/boot/dts/mt6577.dtsi).
- [Sterownik GPT](https://github.com/arzam16/linux-mt6577/blob/9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce/drivers/clocksource/timer-mediatek.c).
- [Sterownik UART MTK](https://github.com/arzam16/linux-mt6577/blob/9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce/drivers/tty/serial/8250/8250_mtk.c).
- Projekt: `current/payload/module/pd10-msdc-pio.c`, `pd10-extra-mmc.c`
  oraz nagłówki polityk i geometrii eMMC. Geometria jest zgodna z logiem
  PD10 z 2026-12-11, lecz nie zastępuje kompletnego obrazu specyfikacji karty.

Modele C są na GPL-2.0-or-later; guest zgodnie z nagłówkami GPL-2.0-only.
QEMU i kernel zachowują własne licencje oraz przypięte źródła.
