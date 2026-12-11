PD10 v31.1-integrated-dev - NIEUKONCZONY PORT ZRODLOWY (NIE RELEASE)

NOWE ZMIANY W STOSUNKU DO ODZYSKANEGO v31.0 DEV
- MT6575 MSDC0/eMMC i MSDC3/SDIO: rzeczywisty port basic DMA (DMA_SA
  0x90, DMA_CTRL 0x98, DMA_CFG 0x9c), bez deskryptorow. Koherentny
  bufor 16 KiB, adres 32-bit, PIO przed/po transferze, status CRC/timeout,
  ograniczone czasowo STOP i kwarantanna hosta/bufora gdy STOP nie dziala.
  eMMC: opcjonalny CMD18/CMD12 (do 32 sektorow), user area read-only,
  brak zapisu, erase, RPMB i boot partition. EXT_CSD i male operacje SDIO
  pozostaja PIO. Brak DMA dla zewnetrznej karty SD (MSDC1).
- BMA250: wake/read/restore na IIO. Weryfikacja ID=03 na tej samej
  zablokowanej magistrali, dopuszczone tylko bity trybu PMU_LPW (0x11).
  Odczyt kontrolny po zmianie, oczekiwanie na swieze XYZ, proba przywrocenia
  poprzedniego stanu takze po bledzie. Nie zmieniono polityki ladowarki.
- AUXADC: standardowy IIO SCALE 2500 mV / 4096 kodow z dokumentacji
  kodu MT6575, nie napiecie baterii. Nadal brak kalibracji PD10.
- DT, builder Manjaro, testy polityki i ograniczen. Zachowane poprzednie
  porty WLAN/ALSA/USB/RTC/KPD. Nie trzeba instalowac v30.23.
  Nie uzyto starych binarnych modulow Androida na nowym kernelu.

URUCHOMIENIE
  bash PD10-v31.1-Integrated-DEV-Manjaro.sh --self-test
Budowa DEV tylko w istniejacym katalogu v30.11, z jawnym PD10_ALLOW_INCOMPLETE=1.
PD10_MSDC_DMA=1 i PD10_BMA_ACTIVE=1 wlaczaja nowe opcje w DT; domyslnie 0.
Domyslnie native audio wymaga poprawnego aktywnego profilu stock; nie ma
potwierdzonego profilu w odzyskanych danych. PD10_AUDIO_NATIVE=0 pomija ten
port, ale NIE naprawia glosnika. USB high-speed nadal opcjonalny i niezweryfikowany.
Skrypt nie flashuje. Nie wydawac/nie instalowac jako pelnego portu.

ZRODLA NOWYCH IMPLEMENTACJI
https://github.com/Demeterp/w732_kernel_src/blob/7fc283d1e0b00d51748c824ed7f311609211d8fe/mediatek/platform/mt6575/kernel/drivers/mmc-host/mt6575_sd.h
https://github.com/Demeterp/w732_kernel_src/blob/7fc283d1e0b00d51748c824ed7f311609211d8fe/mediatek/platform/mt6575/kernel/drivers/mmc-host/sd.c
https://github.com/Demeterp/w732_kernel_src/blob/7fc283d1e0b00d51748c824ed7f311609211d8fe/mediatek/platform/mt6575/kernel/core/mt6575_auxadc.c
https://github.com/torvalds/linux/blob/v5.19/drivers/iio/accel/bma180.c

NIEUKONCZONE: WMT/STP i BT/GPS/FM, pelne WLAN na sprzecie, ALSA playback
bez profilu, capture/HP/mikrofon, USB HS/host/OTG/VBUS, MSDC IRQ/EINT,
DMA MSDC1, SGX/M4U, ISP/JPEG/Vcodec, kamera, HDMI, pelne PMIC/fuel gauge,
CPUfreq/CPUidle/thermal/suspend, orientacja BMA250 i mapa klawiszy/IRQ.
Nie bylo dostepnego pelnego BSP PD10 ani rzeczywistego drzewa ARM 5.19
z toolchainem. Nie kompilowano docelowego obrazu, nie testowano tabletu.

PONIZEJ: HISTORIA STANU POPRZEDNIEGO v31.0 (NIE AKTUALNY STAN DMA/ADC/BMA)
-----------------------------------------------------------------------
PD10 / MT6575 / MT6620 - FULL PORT SOURCE CANDIDATE
NIEUKONCZONY PORT. NIE JEST TO OBRAZ DO WGRANIA.
Baza: v30.23, dodatkowe zmiany z lokalnego drzewa v30.24 scalone.

ZRODLA ODNIESIENIA
- Stock PD10 yecon75_tb_ics, Linux 3.0.13; PD10-stock-fullport-HKFCCbXo.txt,
  PD10-stock-radio-rtc-e6BXQFCU.txt, PD10-stock-hardware-v2-P7yUJUaX.tar.gz,
  PD10-USB-20261210-104341.log. Oryginalne binarne moduly nie sa ladowane.
- MT6575: https://github.com/Demeterp/w732_kernel_src/tree/7fc283d1e0b00d51748c824ed7f311609211d8fe/mediatek/platform/mt6575/kernel
  To referencyjne zrodla innej plyty, nie pelne zrodla PD10.
- MT6620: https://github.com/MediaTek-Connectivity/mt6620/tree/ebc1b2bf704c79438b277c673d411fc6258be6a6
- Linux v5.19: https://github.com/torvalds/linux/tree/v5.19
  Wymagany rzeczywisty commit buildera: 9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce.

ZMIANY W KODZIE
1. WLAN: wylaczenie czterech powiazanych opcji agregacji/enhance, bufory
   bounce z zerowaniem paddingu TX, oryginalny STA/RSN, konfiguracja
   signed regulatory.db i regulatory.db.p7s, wszystkie odzyskane pliki
   firmware w initramfs. WMT/STP nadal nieprzeportowane. Wymaga ARM build.
2. SDIO: scisla polityka CMD53 w trybie runtime (bez fallback do whitelisty
   diagnostycznej), ograniczona konfiguracja CMD52, parametr sdio_max_hz
   dla modulu, domyslnie 1 MHz. Brak DMA/EINT i potwierdzenia szybszego zegara.
3. RTC: rtc_class_ops read_time/set_time, rok 1968+wartosc, 16-bitowy
   protokol 586a/9136/WRTGR, timeout, odczyt kontrolny po zapisie, mutex
   wspolny z zegarem 32k. UI SET CLOCK zapisuje UTC do RTC, podaje wynik.
   Alarm w przygotowanym kodzie, wymagane IRQ; brak wakeup. Nie nadpisuje RTC automatycznie.
4. BMA250: IIO raw XYZ, 10-bit signed, tabela skali z bma180.c w v5.19;
   tylko odczyt, brak potwierdzonej orientacji i automatycznej rotacji.
5. AUXADC: 14 kanalow IIO raw, 12-bit wynik, bit12 gotowosci,
   kontroler i zegar MT6575, pojedyncza konwersja z timeout. Brak
   kalibracji, przeliczania na napiecie baterii, termistor i temperature.
6. Watchdog: standardowy watchdog_device, 16-bitowy klucz 0x2200
   (nie 0x22000000 z nowszego sterownika mtk_wdt), 64Hz, maks. 31s,
   start/stop/ping/timeout. DT wylaczony domyslnie, opt-in PD10_WDT_ENABLE=1.
   Brak potwierdzenia resetu i mapowania na rzeczywistym PD10.
7. NCP1851: power_supply STATUS, odczyt stanu bez zmiany pradu/napiecia.
   Nie jest to pelny sterownik baterii/charge policy; nie zgaduje procentow.

STAN WSZYSTKICH PODSYSTEMOW (KOD != POTWIERDZONE DZIALANIE)
- CPU, boot, RAM, LCD, touch GT827, framebuffer/G2D: zachowana baza.
- Clock/PLL/regulator: rozszerzony CCF, niepelne genpd/OPP i runtime PM.
- GPIO/EINT: zachowana obsluga istniejacych urzadzen, brak wszystkich IRQ.
- RTC, IIO, ADC, charger status, WDT: nowe implementacje powyzej.
- Battery/fuel gauge/PMIC: brak pelnego portu mt6575_battery.c,
  mt6575_fuel_gauge.c, pmic_mt6329*.c; konieczne krzywe i kalibracja PD10.
- CPUfreq/CPUidle/thermal/suspend: brak; core/cpufreq-mt6575.c, ca9_power,
  mt6575_thermal.c wymagaja prawidlowych OPP/napiec/power domains/wake IRQ.
- MSDC/SD/eMMC: zachowana sciezka PIO; eMMC tylko odczyt. Brak DMAengine,
  IRQ i wydajnosci. Stock drivers/mmc-host/sd.c korzysta z osobnego EINT
  dla SDIO; nie podstawiono wewnetrznego IRQ kontrolera jako zamiennika.
- USB: zachowany FS/ACM/MSC; HS eksperymentalny. Brak OTG/host i VBUS.
- WLAN: STA port z v30.23 poprawiony; niepotwierdzony target build.
- WMT/STP: BRAK portu core/wmt_ic_6620.c, wmt_core.c, wmt_func.c,
  linux/hif_sdio.c. Patch combo, reset, koegzystencja i serial/UART niegotowe.
- Bluetooth/GPS/FM: BRAK; zaleza od WMT/STP, HCI/serdev/V4L2 radio,
  fizyczne wyposazenie GPS/FM niepotwierdzone.
- Audio: istniejacy native PCM/MT6329 zachowany. Brak pelnego ASoC
  capture, routing HP/mikrofon, ACCDET/jack, sprzetowych przerwan.
- KPD: pierwotnie BRAK; obecnie polled input (patrz uzupelnienie); drivers/keypad/kpd.c ma 72 bity active-low, brak prawdziwej
  mapy klawiszy PD10 i sciezki przycisku POWER z PMIC.
- SGX/PVR: BRAK; drivers/gpu/pvr/services4, stare ABI i userspace;
  wylaczony po wczesniejszym zawieszeniu. Nie udawac DRM/GPU acceleration.
- M4U/IOMMU: BRAK; referencyjny drivers/m4u ma naglowki, brak implementacji.
  Linux 5.19 mtk_iommu_v1 obsluguje mt2701, nie MT6575. Brak domen, tablic
  stron, TLB flush i bezpiecznych mapowan DMA.
- MDP/SYSRAM/ISP: BRAK; core/mt6575_mdp.c, mt6575_isp.c oraz wspolna
  pamiec/clock/IRQ, potrzebne nowe interfejsy buffer queues i DMA mapping.
- Vcodec: BRAK; kompletnego kodu/ABI firmware nie odzyskano. V4L2 m2m,
  kolejki vb2, IRQ i mapowanie DMA potrzebne. Software media zachowane.
- JPEG HW: BRAK; drivers/jpeg/jpeg_drv_6575_dec.c/enc.c, V4L2 m2m.
- Kamery: BRAK; obecny probe ID nie jest sterownikiem. Brak potwierdzenia
  faktycznych sensorow, sekwencji zasilania, pinow i media graph.
- HDMI: BRAK; brak potwierdzonego transmitera, pinow i kompletnego kodu.

INTEGRACJA I GRANICE WALIDACJI
Zachowuje poprzednie obrazy i oryginalne ustawienia po buildzie. Nie flashuje.
Wymaga zakonczonego katalogu v30.11, nie instalowania v30.23 na tablecie.
Domyslnie zatrzymuje build DEV bez jawnego PD10_ALLOW_INCOMPLETE=1.
Do testu offline: bash PD10-FullPort-Source-Manjaro.sh --self-test
Dostepne tylko naglowki Linux 6.12 x86_64; brak kompilatora i drzewa ARM
5.19 w srodowisku. Przeanalizowano wybrane rzeczywiste pliki upstream,
nie zbudowano calego drzewa vendor ani kompletnego BSP. ARM build i sprzet
niezweryfikowane. Nie uznawac tego za pelny port, nie wgrywac jako release.

UZUPELNIENIE: KANDYDAT ZRODLOWY PO v30.23 (NIE RELEASE)

Scalono odzyskany payload v30.23 oraz nastepny v31.0 DEV;
nie wymaga flashowania v30.23. Oba archiwa przeszly kontrole
SHA256 wedlug oryginalnych skryptow. Ponizsze zmiany sa nowe
w stosunku do odzyskanego v31.0 DEV:
- RTC: implementacja read_alarm, set_alarm, alarm_irq_enable,
  obsluga IRQ z read-clear i one-shot zgodnie z mtk_rtc.c.
  Bez potwierdzonego mapowania IRQ RTC pozostaje bez alarmu.
  Stock IRQ 70 ma aktywna niska polaryzacje; nie utozsamiono
  go bezwarunkowo z aktywnym wysokim GIC SPI 38.
- KPD: 72 aktywne-niskie bity w 5 bankach, polling 20 ms,
  debounce przez dwa zgodne odczyty, Linux input/MSC_SCAN,
  jawne mapowanie yecon,keycodes lub EVIOCSKEYCODE.
  Bez mapy plyty nie deklarujemy dzialania fizycznych klawiszy.
- MSDC/SDIO: poprawiona kolejnosc devres, aby zasilanie i reset
  radia zostaly wylaczone przed zwolnieniem zegara 32 kHz.
  PIO odczekuje przy braku postepu, takze przy niepelnych slowach FIFO.
- Integracja: modul KPD w initramfs, DT i INPUT_EVDEV w configu;
  test dekodowania wszystkich 72 pozycji i testy regresji.

Porownane konkretne pliki referencyjne: MT6575 drivers/keypad/kpd.c,
core/include/mach/mt6575_reg_base.h, mt6575_irq.h,
mt6575_clock_manager.h, drivers/rtc/mtk_rtc.c,
drivers/mmc-host/sd.c, drivers/power/pmic_mt6329.c oraz ncp1851.h;
MT6620 common/core/wmt_ic_6620.c, wmt_func.c, common/Makefile,
drv_wlan/mt6620/wlan/include/nic/mt6620_reg.h,
drv_wlan/mt6620/wlan/os/linux/hif/sdio/sdio.c;
Linux v5.19 drivers/mmc/host/mtk-sd.c, drivers/mmc/core/sdio_irq.c,
drivers/usb/musb/mediatek.c, drivers/rtc/rtc-mt6397.c,
drivers/watchdog/Kconfig i naglowki input.h, rtc.h, interrupt.h, of_irq.h.
Porownanie drzew wskazuje dodatkowo setki plikow BSP, ale nie jest
rownoznaczne z przeniesieniem wszystkich implementacji do 5.19.

BLOKERY, BEZ UKRYWANIA
- Nie odzyskano kompletnego BSP konkretnej plyty yecon75_tb_ics.
  Kod W732 jest referencja innego urzadzenia.
- Oryginalny dump zawiera binarne moduly 3.0.13 i firmware, nie ich
  kompletne zrodla. M4U oraz Vcodec w referencji maja glownie naglowki.
- Brak poprawnej aktywnej probki PCM, niezbednej dla istniejacego
  warunkowego portu audio. Nie potwierdzono odtwarzania na glosniku.
- WMT/STP, BT/FM/GPS, GPU/DRM, IOMMU, kodeki, kamera, pelne PM,
  USB HS/host oraz MSDC DMA pozostaja nieukonczone/niezweryfikowane.
- Brak kompilatora ARM i pelnego drzewa buildera 5.19 w tym srodowisku.
  Testy lokalne i kompilacja trzech zmienionych modulow dla x86_64
  6.12 NIE sa testem docelowego obrazu ARM ani testem PD10.
- Nie wykonano flashowania, nie opublikowano pliku .img.

Artefakt jest kandydatem zrodlowym; standardowe uruchomienie
skryptu blokuje budowe, dopoki port jest nieukonczony.
Nie instalowac jako finalnej wersji.
