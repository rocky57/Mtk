v32.1: patrz INSTALL-PL.txt i CHANGES-v32.1.txt. Ponizszy opis v31 jest historyczny.

AKTUALIZACJA v31.2.7: uruchom bash Patch-PD10-v31.2.7-unified-Manjaro.sh. Zachowany builder i katalog out-v31.2-unified. W v31.2.6 ARM oraz modul WLAN zbudowaly sie poprawnie, ale obraz przekroczyl 6 MiB. Ten build kompresuje surowy initramfs razem z kernelem, z automatycznym fallbackiem XZ i -Os. Nie zmieniono limitu Recovery. Patrz CHANGES-v31.2.7.txt.

PD10 v31.2 INTEGRATED DEV - SOURCE CANDIDATE, NIE PELNY PORT / NIE RELEASE

ZMIANY v31.2 (wzgledem v31.1, wszystkie dotychczasowe moduly zachowane)
1. MT6620 WMT/STP: radio/pd10-wmt.c to rzeczywisty port transportu
   UART w userspace, z obsluga ramek mandatory i full STP, CRC-16/IBM,
   numeracji 3-bit, ACK, ograniczen czasu, duplikatow i odrzucania blednych
   odpowiedzi. Odczyt HCR/HVR/FVR, weryfikacja 6620, patch single E3/E6
   (28-bajtowy naglowek, 1000 B na fragment, pierwszy/srodkowy/ostatni,
   ACK kazdego fragmentu), wake/baud 115200, WMT reset, piec pakietow
   coexistence zgodnie z oryginalnym WMT.cfg, przelaczenie STP full.
   Obslugiwane wprost tylko HVR 8a10 i 8a30: inne rewizje odrzucane.
   Dodatkowy opt-in test BT WMT function on/off i HCI Reset, NIE sterownik
   HCI dla BlueZ. Brak ciaglego STP multiplexera / retransmisji / PSM.
2. UART: MT6575 vendor UART3 (Linux uart2, c100b000) z GPIO71/79 mode1,
   UART4 konsoli niezmieniony. Clock gate 26; czestotliwosc wyliczana z
   odczytanych TOP_CKMUXSEL, TOP_CKDIV0, MAINPLL_CON0/1 zgodnie ze stock.
   Nie przestawia PLL ani zegara CPU. Tylko przy jawnym wlaczeniu DT.
3. SDIO: host MSDC3 zasila MT6620, ale z wmt-before-sdio nie rejestruje
   hosta MMC przed powodzeniem WMT; po potwierdzonych odpowiedziach PID1
   zwalnia blokade. Przy bledzie odcina tylko radio, nigdy eMMC/SD.
   Odczytana rewizja WMT przekazywana do wlan_mt6620.ko: E3 -> WIFI_RAM_CODE
   159280 B, E6 -> WIFI_RAM_CODE_E6 158288 B; legacy bez WMT zachowuje E3
   bez weryfikacji. Nie obiecujemy udanej asocjacji do sieci.
4. eMMC: opcjonalny SDR 4/8-bit (8 linii w fabrycznym msdc0_hw).
   Dozwolone tylko dwa dodatkowe ulotne CMD6 EXT_CSD BUS_WIDTH: 03b70101
   i 03b70201, bez fazy danych, po EXT_CSD i w user area. Wciaz blokada
   zapisu danych, RPMB, erase i konfiguracji boot. Zachowany 1 MHz i
   legacy timing. Linux MMC core porownuje EXT_CSD po zmianie szerokosci.
   MSDC basic DMA oraz BMA250 wake/read/restore pozostaja z v31.1.
5. Integracja: DT, PID1, weryfikacja binarnego statycznego ARM WMT i
   rzeczywistego initramfs w builderze; SHA256 pakietu i wynikowego obrazu;
   stary out-v30.11 i rootfs/.config przywracane. Bez flashowania.

URUCHOMIENIE
  bash PD10-v31.2-Integrated-DEV-Manjaro.sh --self-test
Jeden build w istniejacym katalogu v30.11, nie trzeba instalowac 30.23/31.1.
Nowe eksperymentalne opcje domyslnie 0. Zeby aktywowac WMT, eMMC 4/8 bit,
DMA i BMA250 w jednym buildzie (bez testu BT):
  PD10_ALLOW_INCOMPLETE=1 PD10_WMT_UART=1 PD10_EMMC_WIDE=1 PD10_MSDC_DMA=1 PD10_BMA_ACTIVE=1 bash PD10-v31.2-Integrated-DEV-Manjaro.sh
Opcjonalnie PD10_WMT_BT_TEST=1 razem z WMT: test HCI Reset przed SDIO,
nie uruchamia urzadzenia hci0. PD10_USB_SPEED=high nadal osobna opcja;
pierwszy build z full-speed zachowuje dotychczasowa sciezke debugowania.
Native audio domyslnie wymaga aktywnego profilu stock; brak takiego profilu
w dostepnych danych. PD10_AUDIO_NATIVE=0 pozwala zbudowac bez glosnika.
Uzywaj tylko jako DEV, nie jako zweryfikowanego release.

WERYFIKACJA W TYM SRODOWISKU
- C WMT skompilowany z -Wall -Wextra -Werror na hoście (x86-64).
- PTY: dwa pelne emulowane przebiegi E3/E6 wraz z HCI Reset; 4 negatywne
  scenariusze (obcy chip, nieznana rewizja, NACK patcha, CRC). Weryfikacja
  kazdego bajtu oryginalnych patchy, wszystkich flag fragmentow, ACK i CRC.
- 1 048 576 kombinacji dodatkowej polityki CMD6 + negatywne warunki;
  test kalkulatora zegara. Dotychczasowe testy regresji przechodza.
- Zmienione clk-mt6575-pd10.o i pd10-extra-mmc.o skompilowane dla lokalnych
  naglowkow Linux 6.12.107 x86-64. Nie jest to kompilacja ARM 5.19.
- Testy port.py sprawdzaja narzedzia transformacji i integracje, nie
  przeprowadzone na kompletnym pobranym drzewie vendor WLAN w tym srodowisku.

NIEUKONCZONE / BLOKERY (nie ukrywamy tego za etykieta full port)
- WMT/STP: implementacja bootstrap i jednorazowe HCI, nie pelny transport
  wspolbiezny Bluetooth/GPS/FM, nie zweryfikowany handshake na PD10.
- WLAN: realne SDIO, patch i sterownik STA z poprzedniego portu, bez
  sprzetowego dowodu udanego skanu, WPA, DHCP i transmisji.
- Audio: brak aktywnego profilu stock do potwierdzenia glosnika oraz
  obslugi capture, sluchawek i mikrofonu.
- GPU SGX/M4U, ISP/JPEG/Vcodec, kamery, HDMI: nadal brak pelnego portu.
- USB high-speed nadal eksperymentalne; brak OTG/host/VBUS.
- Zewnetrzny SD (MSDC1) bez nowego DMA. SDIO/EINT i pelna obsluga IRQ
  nieprzeniesione; korzystamy z dotychczasowego pollingu MMC.
- PMIC/fuel gauge, cpufreq/cpuidle, thermal, suspend/resume, orientacja
  i klawisze: niepelne. Nie zmieniono napiec ani ladowarki.
- Brak kompletnego BSP konkretnej plyty, dostepnego drzewa docelowego
  ARM 5.19 i toolchainu. Nie zbudowano obrazu .img tutaj. Nie testowano
  tabletu. Testy emulowane NIE dowodza dzialania sprzetu.

ZRODLA
- Oryginalny uzytkownika mtk_stp_wmt.ko (MT6575/Android 3.0.13),
  mt6620_sw_init 0x5444; odzyskane WMT.cfg oraz firmware E3/E6 i stock
  msdc0_hw (STOCK-EVIDENCE.txt). Stock radio-on/off potwierdza GPIO71/79.
- https://github.com/MediaTek-Connectivity/mt6620/tree/ebc1b2bf704c79438b277c673d411fc6258be6a6/kernel/drivers/staging/mtk_wcn_combo/common
  core/wmt_ic_6620.c, wmt_core.c, stp_core.c, include/stp_exp.h;
  stara sekwencja single patch, parametry i format ramek.
- https://github.com/Demeterp/w732_kernel_src/tree/7fc283d1e0b00d51748c824ed7f311609211d8fe/mediatek/platform/mt6575/kernel
  core/mt6575_pm_init.c, core/include/mach/mt6575_clock_manager.h,
  core/include/mach/mt6575_reg_base.h, drivers/uart/uart.c,
  drivers/mmc-host/sd.c i mt6575_sd.h.
- https://github.com/torvalds/linux/blob/v5.19/drivers/tty/serial/8250/8250_mtk.c
- Historia pozostalych funkcji: PD10-PORT-STATUS-v31.1.txt.
