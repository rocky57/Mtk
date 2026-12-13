# PD10 / MT6575 — QEMU r5: regresja SD i transport Wi-Fi MT6620

Maszyna `mt6575-pd10` dla przypiętego QEMU 10.1.0 uruchamia laboratoryjny
wariant kernela 5.19-rc4. r4 dodaje MSDC3/SDIO i model interfejsu MT6620:
CCCR/FBR/CIS, CMD52/CMD53, ownership, przesyłanie firmware, ACK, kredyty
TX, kolejki RX oraz kontrolowane błędy. Model nie wykonuje kodu firmware
ani nie emuluje radia lub połączenia z routerem.

r5 dodaje scenariusz z fizycznego logu tabletu z 2026-12-13: pełny odczyt
CMD18, a następnie `OUT_OF_RANGE` wyłącznie w odpowiedzi CMD12. Oddzielny
boot `--sd-stop-range` sprawdza poprawne bajty, licznik obsłużonego statusu,
brak pierwszego błędu, zachowanie zegara i `READ_MULTI=1`. Nie wystarczy
odczytać dane po obniżeniu zegara i przejściu na pojedyncze bloki.

[Diagnoza tabletu, poprawki SD i usługi WLAN oraz wyniki r5](../../docs/RUNTIME-REVIEW-v32.6-r2.md).
[Zakres, poprawki produkcyjnego sterownika i wyniki r4](QEMU-WIFI-r4.md).
[Szczegółowy kontrakt modelu MT6620](MT6620-MODEL.md).
**Lokalne testy wykonują rzeczywisty kod C modelu, klienta laboratoryjnego
oraz wybrane funkcje sterownika producenta. Pełny build QEMU, boot ARM
i scenariusze qtest pozostają osobnymi wymaganymi etapami Actions dla nowej rewizji.**

Zachowano poprawkę raportowania PID1 i zamykania qtest z r3.
Historia potwierdzonego wcześniejszego uruchomienia kernela/storage:
[analiza Actions #3](QEMU-BOOT-r3.md); wcześniejsza naprawa ABI:
[QEMU-CRASH-r2.md](QEMU-CRASH-r2.md). Nie mamy pełnej specyfikacji krzemu
MT6575; zakres modelu wynika z podanych źródeł i kontraktów sterowników.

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
| MSDC0/eMMC | Własny kontroler PIO i syntetyczna karta, `0xc1220000`, SPI47 |
| MSDC1/SDHC | Własny kontroler PIO i syntetyczna karta, `0xc1230000`, SPI44 |
| MSDC3/MT6620 | Kontroler PIO+SDIO i model HIF, `0xc1240000`, SPI45; funkcja 1 `037a:020a` |

Model MSDC obsługuje inicjalizację karty, CID/CSD/EXT_CSD, single/multiblock
PIO, jawny CMD12, CMD13, W1C i maskowanie przerwań. FIFO ma 128 bajtów,
uzupełnianych zdarzeniami czasu wirtualnego. Zakończenie po stronie karty
może poprzedzić opróżnienie FIFO. R1b ma osobny stan busy. Reset kontrolera
nie udaje resetu karty.

Zapisy PIO są realizowane tylko na zapisywalnym backendzie; błąd zapisu lub
flush nie staje się sukcesem. Oba testowe media podłączamy domyślnie jako
read-only. SDIO ma własną ścieżkę CMD5/52/53 i skończonych transferów
bajtowych/blokowych; nie jest kartą pamięci. DMA i inne niezaimplementowane
operacje są odrzucane.

**Nie ma emulacji RF/firmware CPU MT6620, Bluetooth, SGX/3D, ekranu, USB, PMIC, PLL,
boot ROM, preloadera ani pełnego zasilania/suspend.** Nie jest to emulator
całego tabletu, Androida ani produkcyjnego pliku Recovery 1:1.

## Actions i cache

Workflow: **PD10 QEMU laboratory**, plik `.github/workflows/qemu-pd10.yml`.
Uruchamia się ręcznie oraz po zmianach laboratorium, hostów MMC i portu MT6620.

Kolejność:

1. Weryfikacja pakietu i testy rzeczywistego kodu C modeli na hoście.
2. Kompilacja przypiętego QEMU z sześcioma plikami C modeli.
3. 18 testów storage/SoC, w tym STOP-only OUT_OF_RANGE, oraz 13 scenariuszy SDIO/HIF przez qtest.
4. Cross-build przypiętego Linuksa i statycznego PID1 w C.
5. Start jądra pod TCG. PID1 sprawdza binding sterowników, geometrię eMMC,
   upływ czasu oraz każdy bajt odczytów SD/eMMC przy LBA0 i LBA7936.
   Dodatkowo wymaga 8 znaczników rzeczywistego klienta Linux SDIO, w tym
   przesłania 159280 B, dwóch transferów i callbacku IRQ przez polling.
6. Oddzielny start `--sd-stop-range` z fizycznym wzorcem `0x80000b00`.
   Wymaga sukcesu całego CMD18/CMD12, licznika `SD_STOP_OOR_IGNORED > 0`,
   braku `SD_FIRST_FAILURE` oraz zachowanego trybu multi i zegara powyżej 1 MHz.
7. Dwa dodatkowe starty z oczekiwaną odmową ownership i brakiem READY.
   Zaliczenie wymaga dokładnej diagnozy oraz pełnego testu storage.
   Razem workflow wykonuje cztery niezależne starty jądra.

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

Przy kończeniu qtest proces jest zatrzymywany i zbierany przed zamknięciem
socketów. Błędny status procesu lub krytyczny komunikat GLib nie mogą zostać
zaliczone jako sukces zestawu. W r5 hash zmienionego modelu i `versions.json` tworzy nowy klucz cache QEMU;
cache kompilatora pozostaje wspólny. Stary emulator nie jest zaliczany jako nowy build.

### Wyniki PID1

Każdy znacznik gościa jest pojedynczym rekordem `/dev/kmsg`, aby zapisy TTY
nie przeplatały się z printk. Initramfs zawiera wymagany węzeł urządzenia,
a `printk.devkmsg=on` w laboratoryjnej linii startowej zapobiega zgubieniu
wyników przez domyślny limit wiadomości. Używamy też poprawnego `oops=panic`.

Runner dopuszcza wyłącznie całe linie LF/CRLF, z rozpoznanym prefiksem printk
lub bez niego. Nie odtwarza znaczników z przypadkowych podciągów. Wszystkie
asercje muszą poprzedzać pierwszy końcowy PASS. Sklejona linia z #3, urwany
PASS, brak odczytu lub błąd kanału raportowania nadal oznaczają FAIL.

## Uruchomienie na komputerze z Ubuntu 24.04

W katalogu repozytorium:

```bash
sudo apt-get update
sudo apt-get install -y build-essential git python3 python3-venv ninja-build pkg-config libglib2.0-dev libpixman-1-dev zlib1g-dev libfdt-dev gcc-arm-linux-gnueabihf libc6-dev-armhf-cross bison flex bc libelf-dev libssl-dev device-tree-compiler ccache

export CCACHE_DIR="$HOME/.cache/pd10-qemu-ccache"
export CCACHE_MAXSIZE=2G
export JOBS=4
lab_dir="$HOME/.cache/pd10-qemu-r5"

bash emulation/qemu/build-qemu.sh "$lab_dir"
python3 emulation/qemu/tests/qtest-pd10.py --qemu "$lab_dir/out/qemu-system-arm" --out "$lab_dir/logs/qtest"
python3 emulation/qemu/tests/qtest-wifi.py --qemu "$lab_dir/out/qemu-system-arm" --out "$lab_dir/logs/qtest-wifi"
bash emulation/qemu/build-kernel.sh "$lab_dir/linux"

media_dir=$(mktemp -d "$HOME/pd10-media-XXXXXXXX")
python3 emulation/qemu/make-media.py "$media_dir"
python3 emulation/qemu/run-linux.py \
  --qemu "$lab_dir/out/qemu-system-arm" \
  --kernel-dir "$lab_dir/linux/out" \
  --emmc "$media_dir/emmc-user.raw" --sd "$media_dir/sd.raw" \
  --log "$lab_dir/logs/linux-boot.log" --timeout 180
```

Laboratoryjny kernel używa tych samych bieżących plików
`current/payload/module/pd10-extra-mmc.c` i `pd10-msdc-pio.c` co build produkcyjny.
Poprawka r5 jest w produkcyjnym sterowniku SD, nie w jego testowej kopii. Build zapisuje SHA-256 ich wejściowych źródeł. Lab DT
dostarcza jawne fixed-clock, fixed-regulator i programowy provider GPIO
dla sekwencji radia; nie odwzorowuje fizycznych napięć, PLL ani pinów. Produkcyjne źródła i obrazy pozostają osobnym buildem.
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

Wybór przez `-global pd10-msdc.fault=NAZWA` steruje testami kart pamięci
(ogólny błąd zegara dotyczy także hosta SDIO). Błędy MT6620 wybiera się osobno:
`-global pd10-msdc.wifi-fault=NAZWA` — patrz `MT6620-MODEL.md`.
Wartość domyślna to `none`.

| Wartość | Kontrakt testu |
|---|---|
| `cmd-timeout` | Pierwszy CMD17/18 kończy się timeoutem komendy |
| `read-crc` | DATCRC pojawia się przy ostatnim odczycie FIFO, test późnego błędu |
| `short-read` | Dostępna jest połowa danych, zgłoszone XFER nie oznacza pełnego bufora |
| `cmd12-busy` | Po pierwszym CMD12 karta pozostaje busy aż do CMD0 |
| `clock-timeout` | Nie pojawia się CKSTB |
| `sd-stop-range` | Jednorazowe SD CMD12 z `0x80000b00` po w pełni odebranym, poprawnym CMD18; zwykłe zwolnienie busy |

Zdarzenia transferu mają testowe opóźnienie 1 µs, a zwykłe busy 50 µs.
Nie są to zmierzone parametry MT6575. Błędy jednorazowe nie są ponownie
uzbrajane przez reset samego kontrolera. Pozwala to odróżniać recovery hosta
od ponownej inicjalizacji karty.

## Stan weryfikacji

Bieżące wyniki i ograniczenia są w `validation.json` i raporcie r2. Poprzedni
[Actions #5](https://github.com/rocky57/Mtk/actions/runs/48753843488), commit
`3314cc8d8517df719e685d58c64c32f89d1c3a9d`, zakończył build QEMU, 17 testów
storage/SoC, 13 scenariuszy Wi-Fi, build ARM i trzy starty gościa sukcesem.
To wynik poprzedniego kodu. Nowy test STOP i czwarty boot wymagają nowego Actions.

Adaptery hostowe kompilują faktyczne źródła modeli, ale nie są pełnym QEMU.
`test-wifi-scenarios-host.py` wykonuje 13 scenariuszy przez jawny adapter C
z komunikacją pipe. Nie może zastąpić wymaganego qtest działającego emulatora.

Odczyt 8192 B eMMC przez gościa nie potwierdza jednego CMD18: sterownik
ma limit jednego bloku, a MMC core używa CMD17. CMD18/CMD12 są potwierdzone
w odrębnym qtest modelu. Zwykły wynik `pread()` SD też nie dowodzi braku
fallbacku; dlatego r5 ma dodatkowy licznik sukcesu i kontrolę parametrów SD.

Powtórz powyższe polecenie `run-linux.py` z flagą `--sd-stop-range` i osobnym
`--log`, aby uruchomić nowy scenariusz. Flagi tej nie łączymy z
`--expect-wifi-failure`. Standardowa karta modelu nadal ma 64 MiB:
scenariusz odtwarza znaczenie odpowiedzi STOP, nie pojemność, timing ani RF
tabletu.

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

Licencje modeli i gościa są podane w nagłówkach każdego pliku. Fixtures
funkcji producenta zachowują przypiętą proweniencję i licencję źródła.
QEMU i kernel zachowują własne licencje oraz przypięte źródła.
