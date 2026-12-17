# PD10 v32.16 — DL1, zegar zdarzeń i diagnostyka

Baza `rocky57/Mtk` to `a1630b6f5ad399321d316de6f8772302a2aae2f9`
z runtime v32.15. Produkcyjny Linux 5.19 jest przypięty do
`9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce`.

## P0 — źródła i zgodność sprzętowa

Przejrzano ścieżki odtwarzania i ich zależności w dwóch drzewach MT6575
z Linuxem 3.0.13. Oba zawierają sterownik MT6329 bank 1, sterownik
głośnika `amp_6329pmic_spk`, mapę AFE i zgodne definicje IRQ oraz SYSRAM
dla DL1. To warianty BSP dla innych produktów. Brakuje dowodu, że ich
konfiguracje płyt lub rewizje PCB są identyczne z `yecon75_tb_ics`.
Z materiału PD10 wynika niezależna zgodność funkcji analogowych,
zegarów ABB i Class D. Szczegóły identyfikacji Androida, hash Image,
adresy symboli i rozróżnienie HAL innego modelu opisano w
[AUDIO-SOURCE-PROFILE.md](../current/payload/native/AUDIO-SOURCE-PROFILE.md).

- [Demeterp/w732_kernel_src 7fc283d1](https://github.com/Demeterp/w732_kernel_src/tree/7fc283d1e0b00d51748c824ed7f311609211d8fe/mediatek/platform/mt6575/kernel)
- [4Fwolf/gs202-kernel-3.0.13 29337a97](https://github.com/4Fwolf/gs202-kernel-3.0.13/tree/29337a97a71535fac5e0d31b5c862e2e76a7bc5b/mediatek/platform/mt6575/kernel)
- [Przypięty Linux 5.19](https://github.com/arzam16/linux-mt6577/tree/9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce)

Surowych aktywnych zrzutów `audio-playing-*.txt` i odpowiadającego im
`audio-flinger.txt` nie było w dostępnych danych. Repo zawiera wyniki
wcześniejszej analizy oryginalnego Image PD10 oraz obserwacje z portu
`DMA=PROGRESS` i zerową macierzą AFE. Te dane potwierdzają tylko opisane
tam fakty. Rewizja układu, aktywny routing PCM stock i fizyczne
połączenie pojedynczego głośnika pozostają do potwierdzenia na egzemplarzu.
Danych z innego HAL nie podstawiono pod zrzut PD10.

Różnica w `Sound_Speaker_Turnon` jest zależna od płytki. Demeterp
przekazuje do `hwSPKClassDTurnOn` parę (1,1), a 4Fwolf używa
`SPK_L_ENABLE/SPK_R_ENABLE` i warunkowo wykonuje init. W analizowanym
Image PD10 potwierdzono parę (1,1), gain (4,4) i 55 ms oczekiwania.
Liczba wyjść wzmacniacza konfigurowanych przez stock nie identyfikuje
fizycznego podłączenia jednego głośnika.
BSP `pmic_mt6329_bank1.c` wykonuje automatyczny trim w inicjalizacji
PMIC, a tor odtwarzania ustawia Class D z wyłączonym trybem trim.
Port zachowuje tę konfigurację odtwarzania i allowlistę banku 1.
Kalibracja przy zimnym starcie wymaga potwierdzenia stanu MT6329
na PD10. Pola trim data i zabezpieczeń PMIC pozostają poza allowlistą.

| Funkcje i źródło 3.0.13 | Zachowanie v32.15 / Linux 5.19 | Brak i adaptacja v32.16 |
|---|---|---|
| `AudDrv_probe`, `AudDrv_Clk_On/Off`, `AudDrv_ANA_Clk_On/Off`, `enable_audio_core` oraz `enable_clock_internal` w `mt6575_clock_manager.c` | `probe_inner` pobiera LARB3 FULL/HALF i AUDIO_CORE. CCF otwiera CORE/F26M, włącza WAY_EN. `begin_path` żąda zegara ABB w SC_CLK_CON, czyści TOP[2,16] z readbackiem. | Zachowana kolejność v32.14/v32.15. SC i CCF obejmują wspólne zasoby, więc reguły refcount/historycznej polityki wyłączenia nie przeniesiono wprost. |
| `Afe_Enable_Memory_Power`, `Afe_Disable_Memory_Power`, `Afe_Set_Reg`, `Ana_Set_Reg`, `Ana_Recover_AudioPlayback` z `auddrv_register.c` | BSP nie programuje dodatkowej domeny przez funkcje memory power. Port używa `readl/writel`, maskowanego RMW, readbacku oraz dziennika odtwarzania wpisów AFE/ABB. | Brak dowodu dla dodatkowego resetu lub zmiany domeny. Zachowano sekwencje i opóźnienia z profilu. |
| `LouderSPKSound`, `AudDrv_Store_Reg_LouderSPKSound`, `AudDrv_Recover_Reg_LouderSPKSound`, `AudDrv_DL1_Stream_Standby`, `AudDrv_Reset` | `pcm_prepare` uruchamia AFE z DL1 wyłączonym, zachowuje 150 µs, a `trigger` włącza DL1. STOP wyłącza IRQ1/DL1 i przekazuje wyciszenie do workera. `close_path` weryfikuje stop przed oddaniem bufora i cofa profil. | Synchronizacja callbacków timera i IRQ przed zwolnieniem transportu, dodatkowy odczyt przed START i po STOP. Czas 150 µs pochodzi z `LouderSPKSound`, pozostałe opóźnienia z istniejącego profilu. |
| `AudDrv_Init_DL1_Stream`, `START_DL1_STREAM`, `AudDrv_Reset_DL1_Stream_Buf`, `AudDrv_DeInit_DL1_Stream`, `auddrv_def.h` i `auddrv_register.h` | Wspólny limit DL1 0x3000 i wyrównanie 32 B. BSP ma aktywne `DL1_USE_SYSRAM`, z alternatywą `dma_alloc_coherent`. Oba porty zapisują BASE 0x040, CUR 0x044 służy do odczytu, END 0x048 jest włącznie. | Zachowano adres DMA i weryfikację BASE/END. `pointer` i `period_elapsed` opierają się na tej samej zatwierdzonej pozycji. Przy przerwie długości pierścienia XRUN zapobiega zgadywaniu liczby zawinięć. |
| `SYSRAM_AUDIO_ALLOC_TIMEOUT/FREE`, `LockOwner_ResMgr/UnlockOwner_ResMgr`, zegary SYSRAM i tabela `ESysramUser_AUDIO` | BSP rezerwuje 30 KiB od 0xc2038000, osobno 2 KiB deskryptorów, i trzyma zegary GDC przy własności. CCF portu zwalnia referencje na STOP, a provider celowo utrzymuje wspólne bramki otwarte. `SYSRAM_SWITCH_BANK=0` w obu BSP. D3/D5 mają wyłączny obszar MMIO i kontrolę SMI +0x30[2]. | D3/D5 używają ALSA copy/fill z granicami, `memcpy_toio` i `wmb`. Własność MFG odrzucana. Brak sprzętowego potwierdzenia transferu audio w tym trybie. |
| `AudDrv_write`, maska 0x1f, 4 bajty na ramkę w `AudDrv_Do_Tasklet` | Coherent DRAM, cały transport AP jako S16_LE stereo. Port odrzuca tłumaczenie audio przez LARB3 MMU 0xc20c1200[2], bez nowej konfiguracji M4U. | `ack` porządkuje zapisy nowych okresów DRAM przez `dma_wmb`. Akceptacja endian, szerokości i master/stereo nadal zgodna z istniejącym profilem. |
| `AudDrv_probe`, `AudDrv_IRQ_handler`, `AudDrv_Do_Tasklet` i `MT6575_AFE_MCU_IRQ_ID` | BSP SPI91 (GIC ID 123), poziom niski, status/W1C w 0x3a4/0x3a8, CNT1 0x3ac. BSP stosuje CNT1 × 4 przy aktualizacji pierścienia i powiadamia `DL_Wait_Queue`. v32.15 ręcznie mapował INT_POL i przekazywał IRQ1 do workqueue. | DT używa SPI91 `IRQ_TYPE_LEVEL_LOW`; `mtk_sysirq_set_type` ustawia bit 27 słowa pod 0xc0009058 we wspólnej blokadzie, GIC dostaje level-high. AFE IRQ1 nadal zapisuje tylko bit 0 W1C. CNT1 to ramki ALSA, rate w IRQ_CON[7:4] pozostaje 9/10 według profilu. D4/D5 zgłaszają postęp z obsługi IRQ1. |
| `mt6575_timer_init`, `mt6575_gpt_init`, `mt6575_gpt_read`, `mt6575_gpt_isr`, `mt6575_irq_set_polarity` i `mt6575_irq_set_type` | BSP GPT1 repeat 13 MHz / HZ, GPT2 freerun 13 MHz, SPI57, W1C. `timer-mediatek.c` korzysta z tych samych GPT1/GPT2 i obsługuje też oneshot. BSP czyta GPT2 trzykrotnie i wybiera wartość środkową, podczas gdy 5.19 używa pojedynczego odczytu MMIO. Płyta dziedziczy TWD z MT6577, o ratingu 350 przy 300 dla GPT. D0/D3 korzystały z timera `delayed_work` i dodatkowej kolejki. | DT PD10 wybiera GPT przez wyłączenie odziedziczonego TWD. Timery audio działają z okresowym tickiem i zachowują bootargs. `timer.c:calc_index` zaokrągla termin aktualnego jiffies do następnego ticka. Kandydat omija dyspozycję workqueue w aktualizacji pozycji. Brakuje pomiaru błędnych odczytów GPT2 na tym PD10, więc nie zmieniono algorytmu clocksource 5.19. |
| `LouderSPKSound`, `AudDrv_ioctl`, stałe SRC/SDM z `auddrv_register.h` i definicje `auddrv_def.h` | BSP kernel konfiguruje test tonu, a pełny routing zwykłego PCM dostaje z HAL. Profil 5.19 używa DL1 master, CONN1/2 do DAC, SRC2, SDM z gain 0x10, bez zapisu do AFE+0x100. | Zachowano D0 oraz D1/D2 (późny SRC2, wariant z 200 µs). Porównywarka sygnalizuje różnice rejestrów z rzeczywistym stock PCM. |
| `pmic_mt6329_bank1.c`, `upmu_common.c`, `pmic_mt6329_hw_bank1.h`, `Speaker_Init`, `Sound_Speaker_Turnon` | MT6329 bank 1, trim/gain i oba wyjścia Class D według materiału PD10, z wyciszeniem i odczytem kontrolnym. Stereo MP3 uśredniane do dwóch równych próbek, sygnały testowe rozdzielają kanały. | Zachowana sekwencja PMIC. Osobne lewy/prawy i dual mono pozwalają sprawdzić, która ścieżka dociera do fizycznego głośnika. |

Nowe odczyty `CONN0` (0x020), `CONN3` (0x02c), `CONN4` (0x030)
i `DL_SDM_CON0` (0x110) pochodzą z `auddrv_register.h` obu BSP. Są
odczytywane przy aktywnej domenie AFE. Polaryzacja jest własnością
domeny IRQ; sterownik odtwarzania zwalnia i odtwarza tylko własne
ustawienia źródła IRQ1 w AFE.

## P1 — interpretacja liczników

Ścieżka IRQ v32.15 opuszczała `poll_pcm` przed inkrementacją `POLLS`,
jeśli watchdog uruchomił się przed pierwszym IRQ. Na D0/D3 zerowe
`POLLS` nie rozstrzyga, czy tymczasem nie obsłużono ticka, czy timer
dostarczył pracę, ale wątek systemowy jeszcze jej nie wykonał. STOP mógł
odczytać CUR bez żadnej próbki użytej do wyliczenia postępu. Log z
`BASE=03b8c000 CUR=03b8ccc0` i bez próbek nie wyznacza prędkości.
Przyczyna braku słyszalnego PCM pozostaje niepotwierdzona na urządzeniu.

Wersja diagnostyki 3 raportuje niezależne `TIMER_CALLS`, `IRQ_CALLS`,
`IRQ_COUNT` po potwierdzeniu IRQ1, `WORK_CALLS` wyciszenia,
`PERIOD_ELAPSED`, `JIFFIES_DELTA` i `HZ`. `CURSOR_BPS` używa sumy
jednoznacznych delt CUR i okna `MEASURED_NS`. Oczekiwane przy S16_LE
stereo to 192000 B/s przy 48000 Hz lub 176400 B/s przy 44100 Hz.
Tempo jest szacunkiem z pozycji pierścienia. Próbki CUR nie mierzą
zawartości audio ani nie wykryją wszystkich wielokrotnych zawinięć przy
skrajnie błędnym zegarze DMA. GPT2, liczba jiffies i IRQ1 dostarczają
osobnych obserwacji do korelacji.

## P2 — uruchomienie na PD10

Ekran AUDIO → test macierzy zapisuje `/run/pd10/audio-test-matrix.txt`.
Dla D0/D3/D4/D5 odtwarza 440 Hz, 1000 Hz, ciszę, impulsy i oba kanały
osobno. Następnie sprawdza tor odtwarzania tonu alarmu i odtwarza do
trzech sekund z istniejącego `music.mp3` z cache. Bez pliku drukuje
`MATRIX_SKIP`. Test alarmu w macierzy wykorzystuje generator alarmu.
Rzeczywiste wyzwolenie przez harmonogram, drzemkę i STOP sprawdza się na
PD10 osobno, z wyłączoną łącznością i wiarygodnym RTC. CLI przyjmuje
opcjonalne `/bin/pd10-media test-tone-matrix /ścieżka/próbka.mp3`.

Każdy etap ma osobny deadline sygnałowy (6–11 s). Po niepowodzeniu
kolejne etapy ruszają tylko po potwierdzeniu w diagnostyce, że DMA i
wzmacniacz stoją, a sterownik nie zatrzasnął awarii. Deadline Linux
wymaga działającego zegara systemowego i wyjścia z nieprzerywalnej
części operacji kernela. Allowlista istniejącego eksportu zapisuje
częściowy log na oznaczoną kartę SD z dotychczasowym protokołem własności
i limitem 64 KiB.

Porównanie z własnymi aktywnymi zrzutami PD10 z `Capture-Active-Audio.sh`:

```sh
python3 current/payload/native/compare-audio-registers.py STOCK_DIR audio-test-matrix.txt
```

Porównywarka raportuje pola AFE, rozmiar i pozycję pierścienia dla
zakończonych etapów o tej samej częstotliwości. `SOFTWARE_PASS` oznacza
ukończoną ścieżkę programową. Do potwierdzenia dźwięku potrzebny jest
odsłuch lub nagranie na fizycznym tablecie.

## P3 — wykonana walidacja

- **PASS, GCC 14.2 i Clang 19** — produkcyjny sterownik z mockami MMIO
  w trybach source i capture fixture, błędy IRQ/DMA/SYSRAM, timer i XRUN,
  STOP/rollback, wyłączność PCM, zależności zegarów oraz kontrola PCM/MP3.
  Test parsera porównał syntetyczny stock z logiem macierzy, wykrył
  różnicę rejestru i odrzucił etap zakończony błędem.
  W `tools/pd10-quality.py` test sieciowy GCC trafił na zajęty lokalny
  port w równoległym przebiegu. Ten przypadek przeszedł po seryjnym
  powtórzeniu. Pełny przebieg Clang przeszedł testy NanoNet.
- **PASS, ARM GCC 14.2** — obiekt produkcyjnego sterownika
  `pd10-audio-native.o` z `-Werror` dla przypiętego 5.19 w obu profilach,
  produkcyjne DT skompilowane i odczytane przez DTC/fdtget, kernel gościa
  ARM skompilowany (`zImage` 3 030 896 B).
- **PASS, QEMU** — przypięty emulator z maszyną `mt6575-pd10` i
  18 qtestów SoC/storage, 13 scenariuszy transportu oraz cztery starty
  gościa (normalny, STOP-only OUT_OF_RANGE, oczekiwana odmowa ownership,
  oczekiwany brak READY). Model GPT/SYSIRQ przeszedł również testy hosta.
  Emulacja nie zawiera toru AFE/MT6329.
- **PASS, testy pakowania** — wrapper `--self-test` w trybie Recovery,
  testy limitu 6 MiB na syntetycznych obrazach, BOOTIMG/SYSTEM ze
  sztucznym nośnikiem i prawdziwym ext4, test trybu ekstrakcji eMMC oraz
  dekodowanie rzeczywistego MP3 z kontrolą błędu braku urządzenia PCM.
- **PASS, częściowy log macierzy na SD** — mock eksportu zapisał
  `audio-test-matrix.txt` przed zakończeniem testu. Pełna bramka
  `test-sd-audio-export.py` ma istniejący FAIL na brakującym
  `sgx-probe.txt`, odtworzony na bazie i w kandydacie. Testy stock
  evidence wymagają katalogu tymczasowego poza chronionym `/tmp/.git`;
  przeszły osobno z `TMPDIR=/dev/shm`.
- **BLOCKED, produkcyjne obrazy ARM** — brak działającego Podmana
  i przygotowanej bazy v30.11. Bez wynikowego Recovery nie ustalono
  rzeczywistego rozmiaru wobec limitu 6 291 456 B.
- **NOT RUN, fizyczny PD10** — brak dostępu do urządzenia i aktywnego
  przechwycenia stock. Do weryfikacji pozostają sygnał na głośniku,
  rzeczywisty bitrate DMA, IRQ/SYSRAM, budzik uruchomiony przez RTC
  oraz eksport na fizyczną kartę SD.

Status wydania **NOT READY**. Patch jest kandydatem do walidacji na PD10.
