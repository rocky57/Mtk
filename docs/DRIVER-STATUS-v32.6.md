# PD10 MT6575 — pełny rejestr sprawdzanych sterowników v32.6

Aktualizacja po starcie v32.6 i poprawka v32.6-r1: [nowy raport runtime](RUNTIME-REVIEW-v32.6-r1.md). Opis poniżej zachowuje wcześniejsze dowody; nowe wyniki i ich ograniczenia są wyszczególnione w raporcie.

Stan projektu: źródła Linux 5.19, własne moduły płyty i odzyskana historia v29–v32.5. Dokument rozdziela implementację, obecność interfejsu i wynik na urządzeniu. Udany `insmod` nie oznacza, że funkcja działa. Kolumna dowodów dotyczy dostarczonych uruchomień do v31.2 i kompilacji do v32.2; nie przenosi automatycznie tych wyników na nowy obraz. Opis watchdog poniżej skorygowano po nowym logu v32.6 z 2026-12-11.

Ścieżki `module/`, `network/`, `radio/`, `gpu/` oznaczają `current/payload/`. Moduły bazowe są zachowane przez builder v30.11 i jawnie wymienione w `prepare.py`; nie zostały usunięte z nowej paczki.

## Układy z implementacją lub częściową obsługą

| Podsystem | Rzeczywista implementacja i Device Tree | Dowód z dostarczonych danych | Pozostały zakres / warunek zaliczenia |
|---|---|---|---|
| CPU, RAM, GIC, timery, UART konsoli | Baza `arzam16/linux-mt6577` + `pd10-common.dtsi`, jeden CPU, konsola UART3 w numeracji Linux | Uruchomienia 5.19, PID1, HOME i pełne logi | Nie jest to port DVFS, thermal ani usypiania |
| Zegary i 32 kHz radia | `clk-mt6575-pd10`, `yecon,pd10-mt6575-clocks`; kontrolowane wyjście RTC32K | LCD/G2D, PMIC/I2C, MSDC i odczyt WMT korzystają z zegarów | Pełna obsługa gating/suspend/resume i CPUfreq niegotowa |
| GPIO i pinctrl | Bazowy `gpio-mt6575-pd10`, `yecon,pd10-mt6575-gpio` | Działające piny LCD, SD, dotyku i zasilania radia | Brak kwalifikacji wszystkich pinów, trybów snu i wake |
| EINT | Bazowy `pd10-mt6575-eint`, w DT tylko wybrane linie AP; GT827 na EINT6 | Zdarzenia dotyku i kalibracja HOME w logach | Nie jest to pełny port EINT dla SDIO/radia, przycisku power i wake |
| I2C0 / I2C2 | `i2c-mt6575-pd10`; `yecon,pd10-mt6575-i2c0`/`i2c2`, ograniczone transakcje PIO | Odczyty GT827, MT6329, NCP1851 i BMA250 | Pełny adapter, DMA/IRQ, arbitraż dodatkowych klientów i suspend niegotowe |
| MT6329, podstawowe regulatory | Bazowy `regulator-mt6329-pd10`, adres `0x60`, VMCH/VGP/VGP2/VUSB | SD, dotyk i USB startowały; statusy napięć są w logach | Nie ma pełnego MFD/regmap/irq/fuel-gauge dla całego PMIC |
| LCD / DPI / LVDS / PWM | Bazowy `pd10-mt6575-display`; natywny RGB565 framebuffer 1024×600 | HOME i widoczne ekrany diagnostyczne | Brak DRM/KMS, kwalifikacji runtime backlight i suspend/resume |
| GT827 | `pd10-gt827`, `touchscreen@5d`, stock config i input/IRQ | Zapis punktów dotyku i kalibracji we wcześniejszych logach | Sprawdzenie nowych obrazów i wybudzania; kalibracja UI nie oznacza obsługi SGX |
| G2D 2D | Wbudowany bazowy `pd10-g2d-v30`, `g2d@c20c5000` | COPY/BLEND z kontrolą pikseli: logi 09:57, 10:06, 10:42/10:43 i 23:18 | Sprzętowe 2D; osobny brak 3D opisany niżej |
| eMMC MSDC0 | `pd10-extra-mmc`, `mmc@c1220000` | v30.16: identyfikacja i odczyt; v31.2: realne błędy zmiany szerokości/DMA i nieudany reset | Patrz `STORAGE-AUDIT-v32.6.md`: stan CMD0/EXT_CSD, obsługa błędu, pełny odczyt SYSTEM i osobny zapis stanu |
| microSD MSDC1 | `pd10-msdc-pio`, `mmc@c1230000` | FAT RO i odczyt danych już przechodziły, bez dowodu trwałej usterki zegara; zmiana właściciela lokalny/USB jest celowa | Wielosektorowe PIO, poprawne zakończenie/przerwanie transferu, pomiar szybkości, checksum kopiowania i wyjmowanie karty |
| USB PHY i MUSB | Bazowy `pd10-mt6575-usb-phy`, `storage/pd10-musb.c`, w DT `dr_mode=peripheral` | CDC ACM i konfiguracja Mass Storage; logi transferu/statusów | High-speed wymaga testu hosta i checksum; brak OTG/host/VBUS control |
| WMT, UART i zasilanie MT6620 | `radio/pd10-wmt.c` + host MSDC3; UART2 Linux, GPIO71/79 | v31.2 odczytuje chip6620 hw8a11 rom8a10, po czym stara tabela odrzuca rewizję | Pełen przebieg patch/ACK/STP i trwały serwis; poprawka tabeli była już w nowszych źródłach |
| SDIO/HIF | MSDC3 (`mmc@c1240000`) w `pd10-extra-mmc` + IRQ w `unified.dts`, zegar do 25 MHz i adaptacyjny fast-poll SDIO; alternatywny diagnostyczny `pd10-mt6620-hif` | v30.16: chip6620 i ownership/HIF; nowsze commity (`80d65f5`) zastąpiły zepsute DAT1 IRQ adaptacyjnym fast-pollem | Sam HIF nie daje `wlan0`; stabilne CMD53 i pełne przejście WPA2→IP wymagają osobnego sprawdzenia |
| Wi‑Fi STA | `network/mt6620` — port vendor `wlan_mt6620`, cfg80211/WEXT, oryginalne firmware, WPA/DHCP | Log v32.2 zawiera kompilację i linkowanie natywnego modułu; brak udokumentowanego WPA2→IP na nowym kernelu | Patrz `WIRELESS-AUDIT-v32.6.md`; sprawdzać interfejs, skan, WPA2, DHCP/DNS i ruch, nie wynik `insmod` |
| Bluetooth | Stock ma `mtk_stp_bt`; `radio/stp-runtime.h`, tryb `serve-bt`, most H4 przez `hci_vhci` z poprawką blokowania (`b1b28d9`), diagnostyka `bt-probe.txt`, włączany przez `PD10_BT_ENABLE` | Testy hosta sprawdzają ramki, CRC, retransmisje, fragmentację; w `boot-c7c1e328` obecny `bt-probe.txt` | Potrzebne sprzętowe HCI Reset, rejestracja `hci0`, ruch kontrolera oraz integracja BlueZ/parowania |
| Audio AFE — diagnostyka | `pd10-audio-diag`, `audio-diag@c2071000` | v30.14–v31.2: ruch DMA, prawidłowy STOP, jawnie cichy bufor | Nie potwierdza głośnika ani analogowego toru |
| ALSA — odtwarzanie | `pd10-audio-native`, włączany tylko ze zweryfikowanym profilem aktywnego DL1 | v31.2: dekodowanie MP3 44,1 kHz stereo do PCM działa | Dostarczone `audio-playing-1..5.txt` są identyczne z idle: DAC_CON0/DL1/Audio_on=0. Brak danych do bezpiecznego aktywnego profilu, brak capture/słuchawek/mikrofonu |
| RTC | Klasa RTC w `clk-mt6575-pd10`; UI `clock-touch-ui.h` umie jawnie ustawić RTC | Licznik jest stabilny, ale wskazuje rok raw42 = 2010; UI słusznie odrzuca tę datę | Nie utożsamiać invalid date z brakiem drivera. Trwałość ustawienia po restarcie i zasilaniu niepotwierdzona; alarm wyłączony bez nazwanego IRQ DT |
| NCP1851 | `pd10-aux-i2c`, adres `0x36`, odczyt statusu + `power_supply` | Powtarzalne wartości STATUS/CTRL/SENSE w pięciu logach | Nie ma zmierzonego prądu z samego IBAT_SET; pełna polityka ładowania i fuel gauge są brakujące |
| BMA250 | Ten sam moduł, adres `0x18`, IIO; opcjonalne wake/read/restore | Stock ma związany BMA250, logi Nano pokazują ID03, XYZ i FRESH111 | Potrzebna zweryfikowana macierz osi i integracja obrotu UI; nie zgadujemy mapy płyty |
| AUXADC | `pd10-auxadc`, `auxadc@c1006000`, kanały raw IIO | W logu v31.2 jest załadowanie modułu | Nie ma potwierdzonych pomiarów każdego kanału, dzielników i kalibracji. To nie jest fuel gauge |
| KPD / przyciski | `pd10-keypad`, `keypad@c100e000`; polling/debounce, MSC_SCAN, EVIOCSKEYCODE | Moduł ładowany w v31.2; stock IRQ103 | DT nie ma `yecon,keycodes`: bez mapy nie obiecywać KEY_VOLUME/POWER; wake i PMIC power key osobno |
| Watchdog RGU | Domyślnie odziedziczony `mtk-wdt`, `mediatek,mt6577-wdt` w `watchdog@c0000000`; `PD10_WDT_ENABLE=1` wybiera eksperymentalny `pd10-watchdog` przez zmianę compatible | Nowy `PD10-USB-20261211-070133.log`: `BIND_watchdog=BOUND:mtk-wdt`. Załadowany obok moduł `pd10-watchdog` nie oznacza, że to on obsługuje urządzenie | Binding potwierdza wybór sterownika; reset i timeout nie zostały sprawdzone. Domyślna opcja 0 nie wyłącza odziedziczonego watchdog. Nie usuwać jego restart handlera ani podtrzymania timera bootloadera na podstawie samego bindingu |
| Rozpoznawanie kamer | `pd10-camera-id`, `camera-probe@c1013000` | OV2659 i OV7675: timeout -110, z wyłączonymi rails/MCLK | Nie potwierdza modelu sensora. Nie ma sensora V4L2 ani gotowej kamery |

## Osobne brakujące porty

| Blok | Co mamy | Czego nie ma |
|---|---|---|
| PowerVR SGX531 3D + Mesa | `pd10-sgx-probe.c` (DRM/GEM/MMU/TA/3D), Mesa 26.2.5 (`MESA_SMOKE=PASS`, `sgx_pd10_backend.c`), integracja `nano-home` (`mesa-gl.h`) | Domkniętego `TA_SUBMIT` + `render3d` (`CLEAR_RGB != 000000`) oraz aktywnego `RENDERER=MESA_GLES2` w `nano-home` |
| M4U / Linux IOMMU | Stock `mt6575_m4u`, eksperymentalne prywatne tabele v29 | Pełnego `iommu_ops`, domen, DMA API, izolacji klientów i obsługi awarii aktywnego DMA |
| Kamera / ISP / sen­sory | Fabryczne ISP IRQ46 i generic `kd_camera_hw`, próby ID w nowym kodzie | Potwierdzonego sensora płyty, sekwencji rails/reset/MCLK, strumienia V4L2 i buforów |
| Vcodec (MFV / JPEG / MP4) | Port `vcodec` (`.port/modules/vcodec/`, `pd10-vcodec-ctl`, testy `vcodec-probe.txt` w logach) | Pełnej integracji sprzętowego dekodera z `nano-home` / `media-worker` (MDP/EIS/FDVT nadal brakujące) |
| GPS i FM | Stock `mtk_stp_gps`, `mt6620_fm_drv`, `mtk_fm_priv`; dodana diagnostyczna macierz sondy GPS dla MT6620 (`6436fce`, `b1b28d9`, `gps-probe.txt`) | Ciągłego transportu NMEA/GPS, sterowników usług FM i potwierdzonych funkcji na płycie |
| Modem / CCCI / CCMNI | Moduły i firmware modemowe widoczne w stock | Portu komunikacji/modemu, netdev oraz potwierdzonego działania 3G w nowym obrazie |
| ACCDET / wejście audio / power key | Odpowiednie tropy stock, wybrane fragmenty PMIC | Pełnego wejścia/input/ALSA capture i IRQ/wake |
| CPUfreq/CPUidle/thermal/suspend | Baza startuje ze stałymi ostrożnymi ustawieniami; bootargs zawierają `nohlt nohz=off highres=off` | Zweryfikowanych napięć/częstotliwości, thermal policy i save/restore urządzeń. Sam spadek CPU_BUSY nie oznacza działającego usypiania |
| HDMI / MATV | Stock zawiera związane `mtk-hdmi`/`MATV_I2C` i urządzenia platformowe | Pełnej identyfikacji części i okablowania egzemplarza oraz portu wyjścia/TV; binding starego drivera nie jest dowodem obrazu na złączu |

Fabryczna lista I2C zawiera też KXTJ2, KXTIK, LIS3DH, MMA8452Q, afa750, MC3250 i fan5405. W `stock/power-i2c.txt` nie mają dowiązań `driver`, podczas gdy BMA250 i NCP1851 je mają. To kandydaci obsługiwani przez wspólny BSP, nie potwierdzone dodatkowe układy zamontowane w PD10. Nie tworzymy dla nich fikcyjnych węzłów DT.

## Sprawdzenie integracji

Zbadano `module/Makefile`, `prepare.py`, `verify.py`, `rebuild.sh`, `unified.dts`, bazowe DTS w `fixture/` oraz obie ścieżki ładowania PID1. Lista `names` zawiera dziewięć modułów bazy; `extra` osiem modułów rozszerzających. Native WLAN zastępuje diagnostyczny HIF, żeby nie uruchamiać obu sterowników na jednej funkcji SDIO. Native audio zastępuje cichy test tylko wtedy, gdy istnieje prawidłowy profil.

`gpu/drivers.json` opisuje 21 nazw sterowników: 13 bieżących modułów Kbuild, pięć dodatkowych modułów bazy, wbudowane G2D, vendor WLAN oraz odziedziczony `mtk-wdt`. `gpu/check-driver-manifest.py` sprawdza, czy każdy moduł kompilowany i pakowany ma opis zakresu, braków oraz warunku funkcjonalnego sprawdzenia. Nie deklaruje sprzętowego PASS.

Pasywny `pd10-driver-status.sh` zbiera rzeczywiste dowiązania `/sys`, rozdziela G2D i SGX, pokazuje klasy RTC/IIO/ALSA/HCI oraz braki bibliotek. Ma uzupełniać logi konkretnych etapów, a nie zastępować ich zieloną etykietą po udanym `insmod`.

Poprawka diagnostyki po logu z 2026-12-11 dodaje identyfikator bootu, uptime snapshotu, surową maskę taint, stan `initstate` modułu WLAN oraz żądanie HCI z DT. Dzięki temu późniejszy eksport CDC nie wygląda jak świeży pomiar; `HCI_DEVICES=0` można odróżnić od niewłączonego `PD10_BT_ENABLE`. Maska taint może zawierać wiele przyczyn i nie wskazuje samodzielnie winnego sterownika.

Źródłem korekty watchdog są przypięte [mt6577.dtsi](https://github.com/arzam16/linux-mt6577/blob/9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce/arch/arm/boot/dts/mt6577.dtsi) oraz [mtk_wdt.c](https://github.com/arzam16/linux-mt6577/blob/9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce/drivers/watchdog/mtk_wdt.c). Ten fork ma osobny wariant MT6577 z kluczem MODE przesuniętym o 8 bitów; nie należy przypisywać mu ustawień wariantów nowszych SoC.

## Źródła dowodowe i zakres logów

W audycie sprzętu wykorzystano wszystkie pięć dostarczonych sesji CDC: `PD10-USB-20261210-095712.log`, `...100641.log`, `...104215.log`, `...104341.log`, `...231853.log`. Pomiary 10:42 i 10:43 są częściowo z tego samego uruchomienia. Powtarzające się bloki eksportu CDC nie są niezależnymi testami.

Sprawdzono także `PD10-stock-fullport-HKFCCbXo.txt`, `PD10-stock-storage.txt`, `PD10-SD-identify-20261209-161012.txt`, `PD10-check-report.txt`; stock `power-i2c.txt`, `radio-on.txt`, `radio-off.txt`, `audio-idle.txt`, wszystkie pięć `audio-playing-*.txt`, `audio-stream-state.txt` i podsumowanie capture. Pliki zdjęć ekranu oraz logi kompilacji są osobnymi dowodami awarii pakowania/startu; nie stanowią testów 3D, dźwięku lub łączności.

Logi build v31.2 i jego kolejnych prób oraz v32.2 wykorzystuje audyt build/storage. Należy odróżniać: błąd C/API, linkowanie `.ko`, pakowanie initramfs/obrazu i start sprzętu. Zaliczony lokalny test x86 ani kompilacja ARM nie dowodzą, że działa sensor, radio czy SGX.

`build-v31.2-unified (5).log`:1889–1900 potwierdza weryfikację pełnego runtime WPA/DHCP i następnie `recovery partition 6 MiB overflow`. Log nie zawiera końcowej liczby bajtów tego obrazu: nie ma podstaw do obiecywania, że pełny Recovery z nowymi modułami i opcjonalnym Bluetooth mieści się w 6 291 456 B. Obecny builder stosuje pojedynczą zewnętrzną kompresję XZ, kontrolowane próby silniejszej kompresji/`-Os` i odrzuca zbyt duży obraz. Wiarygodny rozmiar i margines da dopiero `image-size-report.txt` po rzeczywistej kompilacji ARM wybranego wariantu.

Oryginalne surowe logi pozostają w archiwum diagnostycznym. Do publicznego repo trafiają opisy, kod, rejestr i testy, bez haseł, NVRAM, zrzutów sieci i pełnych logów użytkownika.
