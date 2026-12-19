# Audio MT6575: profil PCM, analog i źródła ustaleń

## Co jest zaimplementowane

`module/pd10-audio-source-profile.h` zawiera wykonywalne, uporządkowane
sekwencje zwykłego PCM z pamięci DL1 do DAC, analogowego wyjścia MT6575,
generatora testowego i wyłączenia toru. PCM jest ograniczone do 48 kHz,
stereo, S16_LE. Konfiguracja obejmuje macierz połączeń, osobne kodowania
częstotliwości DAC i SRC, FIFO, SDM, ABB oraz zasilanie analogowe. Do jej
wykonania nie potrzeba uruchomionego Androida ani aktywnego zrzutu rejestrów.

Profil ma `PD10_AUDIO_SOURCE_PCM_READY=1`: trasa PCM jest zaimplementowana
jako kandydat do próby na PD10. Jednocześnie zachowuje
status `SOURCE_DERIVED_UNVERIFIED`. W v32.19 domyślne pola cyfrowe porównano
z rzeczywistym aktywnym zrzutem Androida z PD10, ale cała sekwencja pozostaje
kandydatem źródłowym, nie zakwalifikowanym profilem `captured`. Testy hosta
nie potwierdzają słyszalnego dźwięku. Rejestracja PCM
oznacza dostępność rzeczywistej ścieżki sterownika do testowania, nie wynik
próby słuchowej.

Wartości analogowe i obsługa wzmacniacza pochodzą z dopuszczonych źródeł
GPL starego kernela. Zgodność analogowej sekwencji oraz wyboru MT6329
Class D sprawdzono również w oryginalnym kernelu PD10. Brakujące fakty
o normalnej trasie cyfrowej ustalono niezależną analizą statyczną publicznie
dostępnej biblioteki binarnej dla MT6575. Szczegóły identyfikacji i granice
tych ustaleń podano poniżej; binarka i deasemblacja nie wchodzą do paczki.

| Część | Implementacja | Źródło ustaleń |
|---|---|---|
| Bias, dekoder, bufory analogowe | `pd10_source_analog` | `AudDrv_Clk_On`, `LouderSPKSound` [K] |
| NCP, LDO, global bias i NVREG | Kolejność zapisów w `pd10_source_analog` | `LouderSPKSound` [K] |
| Zwykłe PCM DL1 → DAC | `pd10_source_pcm`, połączenia `CONN1[27]` i `CONN2[17]`, 48 kHz stereo | Normalny `AFE_MODE_DAC` i `Afe_Set_Stereo` w binarce [L] |
| Format i częstotliwość PCM | `DAC_CON1`: master, stereo, kod `0xa`; SRC2: kod `8` | [L], pomocniczo dekodowanie częstotliwości IRQ w [K] |
| SRC1, SRC2, SDM i zegar FIFO ABB | `pd10_source_pcm`, `pd10_source_tone` | [L], `LouderSPKSound` i `AudDrv_probe` [K], adresy [R] |
| Wewnętrzny generator | Przygotowanie `AFE_UL_SRC_1`; włączenie należy do sterownika | `LouderSPKSound` [K] |
| Wyłączenie analogowe | `pd10_source_poweroff` | Blok power down w `AudDrv_probe` [K] |
| MT6329 Class D | Istniejąca ścieżka PMIC sterownika, zweryfikowana ponownie względem GPL | [S], [P], [U], [H], [B] |

## v32.19: brakujące domyślne pola PCM potwierdzone na Androidzie

Punktem porównania są `mp3-low/proc_audio.txt` i `mp3-high/proc_audio.txt`
z otrzymanego archiwum `PD10-stock-root-20261218-010601-gD7w.zip`.
SHA-256 całego archiwum:
`0caa790b3dbfb24e4b7f55a959ba8f785a7cb17e2951ddc500cb0769fb824c86`.
Plik `fixtures/pd10-stock-pcm-20261218.json` zawiera wyłącznie wybrane
wartości rejestrów i sumy SHA-256 oryginalnych plików pomiarowych dla
`idle`, `mp3-low`, `mp3-high`, `stopped`. Nie zawiera surowych prywatnych
logów, binariów ani danych kont.

Tabele sprzed v32.19 przenosiły maskowane zapisy z `LouderSPKSound()`, lecz nie
odtwarzały wcześniejszej inicjalizacji rejestrów z `AudDrv_probe()`.
W starym kernelu inicjalizacja ta zeruje pełny `AFE_DL_SRC2_1`, zapisuje
`AFE_DL_SRC2_2=0x0000ffff`, pełny `AFE_SDM_GAIN_STAGE=0x1e` i
`AFE_CONN4=0x80000000`. Dopiero później kod odtwarzania ustawia częstotliwość,
wzmocnienie i włącza SRC2. Są to fakty z przypiętego pliku [K], funkcja
`AudDrv_probe`, blok `Initialize AFE Register`.

Nasz Linux zachowywał zastane pola poza maskami. W logu tonu widać
`SRC2=0x8f000003` oraz `SDM_GAIN=0x00007f10`; te wartości nie są pomiarem
działającego PCM, ale pokazują, że pominięte pola mogą pozostać ustawione.
Nowa inicjalizacja obejmuje zwykłą ścieżkę PCM. Nie modyfikuje zachowania
wewnętrznego generatora tonu ani dotychczasowej kolejności zasilania ABB.

| Pole | Aktywny Android | PCM v32.19 | Uzasadnienie |
|---|---|---|---|
| `AFE_CONN4[31]` | `1` | `1`; pozostałe bity zachowane | Wspólne potwierdzenie pomiaru i `AudDrv_probe` |
| `AFE_DL_SRC2_1` | `0x73000603` | `0x83000603`, pełna inicjalizacja | Android ma 44,1 kHz; nasz kontrakt pozostaje 48 kHz; pozostałe pola zgodne |
| `AFE_DL_SRC2_2` | `0xffffffff` | `0xf000ffff` | Przywrócony dolny halfword z inicjalizacji GPL, dotychczasowe spokojniejsze górne wzmocnienie zachowane |
| `AFE_SDM_GAIN_STAGE` | `0x0000001e` | `0x00000010`, pełna inicjalizacja | Usunięcie odziedziczonych pól przy zachowaniu udokumentowanego tłumienia −6 dB |
| `AFE_DAC_CON1` | `0x00080009` | pola `0x0008000a` | Dwa różne kodowania częstotliwości DAC i SRC; nie wolno kopiować `9` dla strumienia 48 kHz |

Dolnemu halfwordowi `SRC2_2` nie przypisujemy niepotwierdzonego znaczenia
„lewy/prawy kanał”. Używamy potwierdzonej wartości startowej z GPL i z obu
aktywnych pomiarów. Tabele nadal nie programują adresów DMA, przerwań ani
bitów startu `AFE_DAC_CON0`; należą one do cyklu ALSA. Pełne zapisy SRC2
i SDM są journalowane, sprawdzane przez odczyt zwrotny i odtwarzane przy
wyjściu lub błędzie. Nie nadpisują podczas zakończenia poprzedniego stanu
wyłącznie stałymi „zerami”.

Nie przenosimy `AFE_CONN3=0x570` tylko dlatego, że występuje w pomiarze:
ta sama wartość jest obecna już w `idle`, a potwierdzona trasa DL1 do DAC
używa `CONN1[27]` i `CONN2[17]`. `DL1_BASE=0xc2038000`, bufor 12 KiB oraz
`IRQ_CNT1=0x600` są parametrami konkretnego strumienia Androida, nie nowymi
stałymi dla wszystkich wariantów transportu ALSA.

Analogowe `AUDIO_CON*`, NCP i LDO pozostają osobnym obszarem weryfikacji.
Format `0x404[0x1818]` w `AUDIO_CON4` oznacza rzeczywisty odczyt
`Ana_Get_Reg` i kopię `Ana_Get_Backup_Memory`, co potwierdza funkcja
odczytu `/proc/audio` w [K]. Tych dwóch wartości nie wolno zamieniać.
Migawka aktywnego stanu nie odtwarza kolejności przełączeń zasilania ani
opóźnień; dlatego v32.19 zachowuje sekwencję analogową GPL i ograniczenia
wzmocnienia. Nie jest to deklaracja kompletnego dopasowania ABB do Androida.

Test `native/test-audio-source-profile.py` kompiluje produkcyjny nagłówek,
sprawdza jego wpływ na niezerowy stan wejściowy oraz porównuje pola
niezależne od częstotliwości z obiema aktywnymi migawkami. Test sterownika
`native/test-audio-driver.py` wykonuje rzeczywiste funkcje prepare/close
i sprawdza rollback; wyniki hosta nie zastępują odsłuchu na PD10.

## Przypięte źródła

Źródła GPL wykorzystane do tabel analogowych, generatora i potwierdzenia
sterowania wzmacniaczem pochodzą z `4Fwolf/gs202-kernel-3.0.13`, commit:

`29337a97a71535fac5e0d31b5c862e2e76a7bc5b`.

Sprawdzono rzeczywiste nagłówki plików. W tych wersjach nie ma oznaczenia
`proprietary` ani `confidential`; sterownik audio deklaruje
`MODULE_LICENSE("GPL")`, a `kernel/COPYING` zawiera GPL v2. Autorem
oryginalnego sterownika jest MediaTek; nagłówek wymienia Chipenga,
Stana Huanga i Charliego Lu. Nowe tabele zachowują oznaczenie GPL-2.0-only.
Nie dołączono HAL-a, firmware ani kodu z deasemblacji.

| ID | Plik | Git blob SHA-1 | SHA-256 pobranej treści |
|---|---|---|---|
| K | `mediatek/platform/mt6575/kernel/drivers/sound/auddrv_kernel_driver.c` | `5391955d537eb047ad7f647d8ae5f6f364d12fc2` | `e91e01cde365b5d6748c217e7dd8519aab08a0e4d970fb54825145bf1b88f0f2` |
| R | `mediatek/platform/mt6575/kernel/drivers/sound/auddrv_register.h` | `64e7ee1a70570a5d0d3a7fd22624d7950594e0d2` | `891f8add28e3a127db68ec9a407f10be38831e6feb3b2372bb1fd915c6c180de` |
| S | `mediatek/custom/common/kernel/sound/amp_6329pmic_spk/yusu_android_speaker.c` | `91610d0c0d9d9ebd876071ddd1167338dd85a8f2` | `62d77b88cb6f34b75c419bc975ce268fd3980af1d986af5979fa652cba9cfad7` |
| P | `mediatek/platform/mt6575/kernel/core/mt6575_pmic_feature_api.c` | `f90f4231299e25968a76e69cd01d2f6ac10b4e49` | `4c886556bf5c0d1cb87626302d8f9bea82611a967872781fa23bec829a0b77dc` |
| U | `mediatek/platform/mt6575/kernel/drivers/power/upmu_common.c` | `bdde362892c0cc8c1dfd938c1fbea1b9f047f74e` | `e1d69a78442694c423167628e0caf6977d0f01701e677ea097df6fc5b8b21c51` |
| H | `mediatek/platform/mt6575/kernel/core/include/mach/upmu_hw.h` | `112880a19a2fe1f7a3af3450c344de0945ec0f40` | `55ec5fa9c467edb078b1f457af842a08c6aacfd4425b89ae92d365a3f06621a0` |
| B | `mediatek/platform/mt6575/kernel/core/include/mach/pmic_mt6329_hw_bank1.h` | `65013ba794f340805c66f0c69fec4eccf0acf67c` | `3e50a2d9630869af4127be2e674ef0b228939cd93ebd522e23664650b4ea93c2` |

Linki do przypiętych plików:

- [K — sterownik audio](https://github.com/4Fwolf/gs202-kernel-3.0.13/blob/29337a97a71535fac5e0d31b5c862e2e76a7bc5b/mediatek/platform/mt6575/kernel/drivers/sound/auddrv_kernel_driver.c).
- [R — mapa rejestrów audio](https://github.com/4Fwolf/gs202-kernel-3.0.13/blob/29337a97a71535fac5e0d31b5c862e2e76a7bc5b/mediatek/platform/mt6575/kernel/drivers/sound/auddrv_register.h).
- [S — głośnik MT6329 Class D](https://github.com/4Fwolf/gs202-kernel-3.0.13/blob/29337a97a71535fac5e0d31b5c862e2e76a7bc5b/mediatek/custom/common/kernel/sound/amp_6329pmic_spk/yusu_android_speaker.c).
- [P — funkcje PMIC](https://github.com/4Fwolf/gs202-kernel-3.0.13/blob/29337a97a71535fac5e0d31b5c862e2e76a7bc5b/mediatek/platform/mt6575/kernel/core/mt6575_pmic_feature_api.c).
- [U — mapowanie funkcji PMIC na rejestry](https://github.com/4Fwolf/gs202-kernel-3.0.13/blob/29337a97a71535fac5e0d31b5c862e2e76a7bc5b/mediatek/platform/mt6575/kernel/drivers/power/upmu_common.c).
- [H — maski i przesunięcia bitów PMIC](https://github.com/4Fwolf/gs202-kernel-3.0.13/blob/29337a97a71535fac5e0d31b5c862e2e76a7bc5b/mediatek/platform/mt6575/kernel/core/include/mach/upmu_hw.h).
- [B — adresy banku 1 MT6329](https://github.com/4Fwolf/gs202-kernel-3.0.13/blob/29337a97a71535fac5e0d31b5c862e2e76a7bc5b/mediatek/platform/mt6575/kernel/core/include/mach/pmic_mt6329_hw_bank1.h).
- [Licencja kernela](https://github.com/4Fwolf/gs202-kernel-3.0.13/blob/29337a97a71535fac5e0d31b5c862e2e76a7bc5b/kernel/COPYING).

## Brakujące fakty o PCM: niezależna analiza binarna

Materiał [L] to plik
`proprietary/lib/libaudio.primary.default.so` z repozytorium
`chijure-android-system-development/android_vendor_lge_vee5ss`,
przypięty do commitu `c8d3eb947c42f39dbaefc13eb444b139c1e7d200`.
Jest to ELF32 ARM little endian, 440 316 bajtów.

- [L — dokładny plik w przypiętym drzewie](https://github.com/chijure-android-system-development/android_vendor_lge_vee5ss/blob/c8d3eb947c42f39dbaefc13eb444b139c1e7d200/proprietary/lib/libaudio.primary.default.so).
- Git blob SHA-1: `afb4148b983e630dd76c336983c387ecc1aefcde`.
- SHA-256: `31207bfdbe1516b2db4fc504b81f5840b31af4385de50613aa1c193d36bb750a`.
- [Konfiguracja wspólnej platformy LG MT6575](https://github.com/chijure-android-system-development/android_device_lge_mt6575-common/blob/654f6fae831519be5761460e9bd9a1a37272c70b/BoardConfigCommon.mk), commit `654f6fae831519be5761460e9bd9a1a37272c70b`, wskazuje `TARGET_BOARD_PLATFORM := mt6575`, Cortex-A9 i `androidboot.hardware=mt6575`; opis obejmuje `vee5ss`.

To identyfikacja układu i technicznych ustawień rejestrów, nie deklaracja,
że płytka LG ma okablowanie PD10. Analogowy wybór oraz wzmacniacz PD10
sprawdzono osobno. Nie skopiowano kodu HAL, dekompilacji ani algorytmów
tej biblioteki. Nowa implementacja stosuje ustalone pola sprzętowe we
własnym cyklu ALSA i łączy je z sekwencją GPL.

Eksportowany `AudioAfe::SetAfeReg` pod adresem ELF `0x1e574` przyjmuje
offset, wartość i maskę, a następnie przekazuje te pola do IOCTL
`0xc0044300`. To pozwala odróżnić żądania zapisu rejestru od stałych
niezwiązanych z konfiguracją sprzętu. Poniższe adresy są adresami
wirtualnymi ELF dokładnie tego pliku [L].

| Ustalenie | Miejsce w [L] | Wdrożone pole |
|---|---|---|
| Normalny tryb DAC, z DL1 | `Afe_DL_Start` `0x1f7a8`, gałąź trybu 0 od `0x1f87c`; tekst diagnostyczny `AFE_MODE_DAC` przy `0x57dc4`; włączenie `DAC_CON0[1]` | Zwykłe PCM z pamięci; generator bit 30 pozostaje wyłączony |
| Para połączeń stereo | Wywołania przy `0x1f8dc` i `0x1f8f0`; ta sama para w `Afe_Set_Stereo` `0x20790` | `AFE_CONN1` `+0x024`, maska/wartość `0x08000000`; `AFE_CONN2` `+0x028`, maska/wartość `0x00020000` |
| Częstotliwość SRC 48 kHz | `Afe_Get_DL_SR_Index` `0x1e914`, rozpoznanie 48000 i wynik 8; zapis `0x1fa54` | `AFE_DL_SRC2_1[31:28] = 8` |
| Osobny kod częstotliwości dla DL1 | Tabela przy `0x57900`: `0,1,2,4,5,6,8,9,10`; zapis `0x1f99c` | Indeks SRC `8` daje `AFE_DAC_CON1[3:0] = 10`, czyli `0xa` |
| Master i stereo | Zapis `0x1f99c` ustawia bit 19 dla DL1 master; zapis `0x1f9cc` i gałąź `0x1fd44` czyszczą bit 20 dla maski kanałów 3 | `AFE_DAC_CON1`, maska `0x0018000f`, wartość `0x0008000a` |
| Format próbek | `Afe_Set_Stream_Format` `0x1e1dc` akceptuje format 1; `Afe_Set_Stream_Channel` `0x1e1f0` przyjmuje maski 1/3 | Kandydat udostępnia wyłącznie S16_LE stereo |
| SRC1 i SDM | Zapisy `0x1f904`, `0x1f918`, `0x1f92c` | `AFE_DL_SRC1_1` `+0x100`, bit 0 = 1; SDM `+0x110 = 0x08800000` |
| FIFO ABB | Zapis `0x1f958` do starego adresu `0xfd114100` | `ABB_WR_PATH0` `+0x100`, maska/wartość `0x8020` |
| SRC2: upsampling, gain, enable | Zapisy `0x1fa68`, `0x1fa7c`, `0x1fa90` | Bity 25:24 = 3, bit 1 = 1, bit 5 = 0, bit 0 = 1 |
| Usunięcie mute obu kanałów | `Afe_DL_Unmute` `0x208e0`, gałąź trybu 0 | `AFE_DL_SRC2_1[4:3] = 0` |

Kod `0xa` częstotliwości pamięci **nie może zostać zastąpiony kodem `8`**
używanym w SRC. Tę różnicę test sprawdza osobno. Nazwy logicznych portów
macierzy, takie jak `I05` czy `O03`, nie zostały zachowane w tym materiale.
Nie przypisujemy więc symbolicznych nazw ani fizycznej kolejności L/R
do obu bitów połączeń; to ostatnie pozostaje elementem próby na urządzeniu.

Profil PCM celowo używa SDM gain `0x10`, opisanego w nagłówku GPL [R] jako
domyślne −6 dB, zamiast `0x1e` widocznego w [L]. SRC gain `0xf000` pochodzi
z jawnie opisanego punktu 0 dBv w [K]. Pole mute speed `SRC2[10:9] = 3`
pochodzi z `AudDrv_probe` [K]. Przed v32.19 łączny zapis SRC2 miał maskę
`0xf300063b` i wartość `0x83000603`; v32.19 zachowuje wartość i odtwarza
pełną inicjalizację opisaną powyżej. Te trzy elementy są świadomym
połączeniem niezależnie udokumentowanych pól, a nie odtworzeniem całego
HAL-a. DMA, IRQ oraz włączenie AFE/DL1 należą do sterownika ALSA i nie są
częścią tabeli profilu.

## Sprawdzenie z oryginalnym kernelem PD10

Z dostarczonego archiwum `PD10build (3).zip` przeanalizowano plik
`TabletOS-Nano-PD10-pKbnI7Yc/out/boot-original.img`. Nie trzeba było
uruchamiać Androida. To obraz o rozmiarze 3 743 744 bajtów i SHA-256:

`b3639902978ac44495a9414e610263825fd3e68a7d96caadda5ea272ef285035`.

Obraz ma nagłówek Android z rozmiarem strony 2048. Payload kernela
zawiera nagłówek MTK; rozpakowany Image ma 6 667 812 bajtów i SHA-256:

`57772d685f7e03e9a628ae7ad3c470f8500963ff1e8d99b46270e6c74abdaeb2`.

Jego napis wersji identyfikuje Linux 3.0.13, kompilację z 21 listopada
2012 r. Odczytano 36 345 nazw z `kallsyms`; bazowy adres Image to
`0xc0008000`. Sprawdzenie eksportowanych nazw i wywołań daje:

| Funkcja PD10 | Adres | Co potwierdza |
|---|---|---|
| `Speaker_Init` | `0xc0393784` | `hwSPKClassDInit`, początkowy gain `(4,4)` oraz analogowe obejście voice gain |
| `Sound_Speaker_Turnon` | `0xc03936cc` | Tryb speaker `(0,0)`, włączenie obu kanałów Class D `(1,1)` i 55 ms oczekiwania |
| `LouderSPKSound` | `0xc032e738` | Zgodność wartości analogowych i tonu z [K], w tym oba etapy `AUDIO_CON9=0x52`, potem `0x57` |
| `AudDrv_Clk_On` | `0xc0329c60` | Zegar audio, skasowanie bitu 16 TOP i bitu 1 bias w `AUDIO_CON3` |
| `AudDrv_ANA_Clk_On` | `0xc032a6d8` | Żądanie zegara magistrali analogowej przy pierwszym użyciu |
| `Afe_Set_Reg` | `0xc032ef80` | Interfejs zapisu AFE używany przez stary kernel i jego IOCTL |

Sprawdzenie 147 bezpośrednich wywołań `Afe_Set_Reg` wykazało, że zapisy
macierzy w samym kernelu służą resetowi, odtworzeniu snapshotu albo
obsłudze danych IOCTL. Nie znaleziono tam samodzielnej, kompletnej
konfiguracji zwykłego odtwarzania DL1. Wyjaśnia to, dlaczego analog
można odtworzyć z kernela 3, a brakujące połączenia wymagały dodatkowych
faktów [L]. Nie oznacza to wymagania aktywnego zrzutu Androida.

Najnowszy dostarczony log `PD10-USB-20261214-233427.log` pokazywał
`DMA=PROGRESS`, 40 poprawnych ruchów i `STOP=OK`, ale jednocześnie
zerowe `AFE_CONN0`–`AFE_CONN4` oraz brak kart dźwiękowych. Ruch DMA
potwierdzał transport do DL1; nie potwierdzał połączenia z DAC,
zasilania analogowego ani rejestracji ALSA. Nowy profil i sterownik
uzupełniają te odrębne elementy.

## Dlaczego kolejność jest częścią implementacji

`LouderSPKSound` najpierw zapisuje `AUDIO_CON9=0x0052`, następnie
`AUDIO_CON14` i `AUDIO_CON17`, a dopiero potem `AUDIO_CON9=0x0057`.
Zastąpienie tego listą końcowych wartości usuwa etap uruchamiania
dekodera. Tabela kroków zachowuje oba zapisy. Przed nimi włącza bias
przez skasowanie bitu 1 w `AUDIO_CON3`, tak jak `AudDrv_Clk_On`. [K]

Analogowe kroki używają masek `0xffff`: te same rejestry są obsługiwane
jako 16-bitowe w `AudDrv_probe` i w definicjach rejestrów. Nie zmieniamy
nieopisanych górnych połówek słów. To świadome zawężenie maski względem
niektórych zapisów `0xffffffff` w starym teście. [K], [R]

Źródło daje następującą kolejność zasilania: `AUDIO_NCP0`, `AUDIO_NCP1`,
`AUDIO_LDO0`, `AUDIO_LDO1`, `AUDIO_LDO2`, `AUDIO_GLB0`, `AUDIO_GLB1`,
`AUDIO_REG1`. Profil ją zachowuje. W tym fragmencie źródło nie wprowadza
opóźnień między zapisami, więc profil nie dodaje domyślonych,
nieudokumentowanych czasów. [K]

Sekwencja wyłączenia najpierw wyłącza bufory, DAC i bias przez
`AUDIO_CON3`, potem resetuje dekoder, wyłącza low-noise bias kanałów,
NCP, LDO i NVREG. `AUDIO_GLB0` pozostaje bez wymuszonego power down,
zgodnie z komentarzem w `AudDrv_probe`. Zapisanie stanu przed zmianami
i kontrolowane przywrócenie należy do wykonawcy w sterowniku. [K]

Wspólna tabela wyłączenia zawiera zarówno SRC1 PCM (`AFE+0x100`), jak
i rejestr generatora (`AFE+0x118`). Wykonawca ogranicza każdy zapis
wyłączenia do masek faktycznie zapisanych w dzienniku bieżącej sesji.
Dzięki temu próba tonu nie dotyka SRC1, którego nie używała, a zakończenie
PCM zachowuje rejestr generatora. Dotyczy to również częściowego błędu
inicjalizacji i pól, których zapisano tylko część bitów. Następnie
odtwarzany jest zapisany stan, w odwrotnej kolejności.

Cykl ALSA jest świadomym dostosowaniem kolejności uruchamiania. W [L]
normalny `AFE_MODE_DAC` włącza DL1, następnie AFE i czeka 200 µs
(`usleep`, wywołanie `0x1fa14`), po czym konfiguruje SRC2. Stary test
GPL włącza samo AFE, czeka 150 µs i dopiero włącza generator [K]. Nowy
`pcm_prepare` programuje profil i adresy DMA, zeruje bufor, uruchamia
samo AFE, sprawdza odczyt i czeka 150 µs przed włączeniem wzmacniacza.
DL1 pozostaje wyłączone do `pcm_trigger(START)`. To własna integracja
z cyklem ALSA, oparta na potwierdzonym wzorcu stabilizacji AFE; nie
przedstawiamy jej jako identycznej kolejności starego HAL-a.

## Generator, gain i wzmacniacz

Wewnętrzny generator używa `AFE_UL_SRC_1=0x08828828`; komentarz
`LouderSPKSound` opisuje częstotliwości 750 Hz i 1,5 kHz. Jego włączenie
następuje przez `AFE_DAC_CON0` bit 0, co najmniej 150 µs oczekiwania,
a następnie `AFE_TOP_CONTROL_0` bit 30. Ten test nie włącza bitu DL1
i nie czyta próbek PCM z bufora DMA. [K]

| Pole | Wartość i znaczenie w dostępnym źródle |
|---|---|
| `AFE_DL_SRC2_2[31:16]` | `0xf000`: 0 dBv; `0x0040`: −66 dBv; `0`: mute [K] |
| `AFE_SDM_GAIN_STAGE[5:0]` | Nagłówek opisuje `0x10` jako domyślne −6 dB; generator źródłowy używa `0x1e` [K], [R] |
| MT6329 speaker gain | Kod `4`: +15 dB; kod `6`: +21 dB [S] |
| Speaker warm-up | 55 ms [S] |

Nie wyprowadzamy z tych punktów nieudokumentowanej tabeli dB dla
pozostałych wartości. Kod gain `0` można opisywać jako najniższy kod,
ale te pliki same nie podają wprost jego wzmocnienia w dB. Sterownik
musi ograniczyć poziom przed włączeniem generatora; wartość `0xf000`
w tabeli jest wartością referencyjną starego testu, nie deklaracją
bezpiecznej głośności na każdej płytce.

Łańcuch [S] → [P] → [U] → [H], [B] potwierdza mapowanie używane przez
sterownik PD10:

| Bank 1 MT6329 | Maska | Znaczenie |
|---|---|---|
| `0x46`, `0x4c` | `0x14` | Trim bit 4 i wybór klasy wzmacniacza bit 2; Class D ustawia oba na 0 |
| `0x47`, `0x4d` | `0x07` | Gain lewego i prawego kanału |
| `0x55` | `0x0c` | `SPKAB_FB_ATT`, wartość referencyjna `1 << 2` |
| `0x4b`, `0x51` | `0x40` | Wybór receiver/speaker; speaker ustawia 0 |
| `0x15` | `0x02` | Speaker clock power down; 0 przed włączeniem kanałów |
| `0x46`, `0x4c` | `0x01` | Enable lewego i prawego kanału |

Przy wyłączaniu oba kanały mają być wyłączone przed zatrzymaniem
zegara. Tę kolejność podaje `hwSPKClassDTurnOff`. Sama poprawność
mapowania nie dowodzi, że każdy wariant płytki MT6575 ma to samo
okablowanie wyjścia. Źródłowy projekt gs202 ma także konfiguracje
wzmacniaczy sterowanych GPIO; nie przeniesiono ich na PD10. [S], [P]

## Dlaczego sam kernel nie zawierał całej konfiguracji

W sprawdzonym kernelu 3.0.13 `AFE_CONN0`–`AFE_CONN4` są zerowane przy
inicjalizacji, zapisywane do snapshotu i przywracane. Sterownik
udostępnia też IOCTL do ustawiania rejestrów. Nie znaleziono w nim
kompletnej inicjalizacji zwykłego DL1 → DAC. Generator nie jest
zamiennikiem tego brakującego dowodu. [K]

Sprawdzono dodatkowo:

- [4Fwolf/gs202-kernel-3.4.5, commit `9eaff65837f61cccbc3b5946ea0651ebc19ab002`](https://github.com/4Fwolf/gs202-kernel-3.4.5/tree/9eaff65837f61cccbc3b5946ea0651ebc19ab002/mediatek/platform/mt6577/kernel/drivers/sound): ta sama architektura zapisu/przywracania konfiguracji w sterowniku MT6577.
- [4Fwolf/signal75-kernel-3.10.61, commit `c97c9b7ff5d4d5b55356e92a514919af216e6b62`](https://github.com/4Fwolf/signal75-kernel-3.10.61/blob/c97c9b7ff5d4d5b55356e92a514919af216e6b62/drivers/misc/mediatek/sound/mt6575/auddrv_kernel_driver.c): brak niezależnej tabeli normalnego połączenia w tym pliku.
- [4Fwolf/signal75-77_kernel_3.4.67, commit `bcca0b70dc87e8ba7af8878666076f7baf6c6b7a`](https://github.com/4Fwolf/signal75-77_kernel_3.4.67/blob/bcca0b70dc87e8ba7af8878666076f7baf6c6b7a/kernel/sound/soc/mediatek/Kconfig): obecny tam driver ASoC jest oznaczony jako `SND_MT_ALSA_6582`. Jego macierz połączeń nie stanowi dowodu mapy MT6575.
- [Publiczny log w732, commit `7fc283d1e0b00d51748c824ed7f311609211d8fe`](https://github.com/Demeterp/w732_kernel_src/blob/7fc283d1e0b00d51748c824ed7f311609211d8fe/kernel/k1): pokazuje `AFE_CONN3=0x570`, ale również `AFE_DAC_CON1=0`, SRC wyłączony i analogowe LDO wyłączone. Tego nie można uznać za aktywne odtwarzanie.

Znaleziono HAL `AudioAfe.cpp` / `AudioAnalogAfe.cpp` oraz `AudioMeta.cpp`
w drzewie signal75-77, ale pliki mają nagłówki `confidential/proprietary`.
Zgodnie z instrukcją projektu nie przeniesiono ani nie odtworzono ich
kodu. Sam fakt, że plik znajduje się na publicznym GitHubie obok
kernela GPL, nie rozstrzyga jego licencji.

Odnaleziono również pełny dokument MT6575 v0.92 w publicznym repozytorium
EnJens/MediaTek-documents. Plik ma 92 206 213 bajtów i Git blob
`5109339ccb76a50db5cfad7b57e665987fb2fb91`; pobranie nie powiodło się
z powodu błędu transportu. Nie przedstawiamy jego zawartości jako
przeczytanego dowodu. Mniejszy `Audio_Design_and_Interface_v2.0.0.pdf`
dotyczył starszych układów, więc nie wykorzystano go do wartości MT6575.

Brakujące pola `AFE_DAC_CON1` oraz `AFE_CONN*` zostały następnie
potwierdzone niezależnie w [L] i zaimplementowane w `pd10_source_pcm`.
Nie korzystamy z opisanych powyżej wykluczonych plików jako podstawy
ich wartości. Konfiguracja analogowa i Class D ma dodatkowo zgodność
z obrazem PD10. Taki zestaw wystarcza do konkretnego kandydata PCM;
nie zastępuje walidacji na rzeczywistym urządzeniu.

## Co pozostaje do sprawdzenia na urządzeniu

- Słyszalny wynik generatora oraz zwykłego pliku PCM — oddzielnie.
- Poprawna fizyczna kolejność lewego i prawego kanału, poziom głośności
  i brak przesterowania, szumów oraz trzasków przy starcie i zatrzymaniu.
- Stabilność zegarów podczas dłuższego odtwarzania i zmian obciążenia.
- Powtarzane otwarcie, zamknięcie i przejście PCM → ton → PCM na PD10.

Ten profil obejmuje głośnik i odtwarzanie 48 kHz stereo. Nie jest
implementacją nagrywania, wykrywania słuchawek, pełnego miksera
wszystkich analogowych wyjść ani pozostałych częstotliwości.
Nie dostarcza także portu SGX, DVFS lub BlueZ. Status tych części
projektu pozostaje odrębny od tej implementacji audio.

## Walidacja

`test-audio-source-profile.py` kompiluje rzeczywisty nagłówek C i sprawdza
jego dane. Osiem testów obejmuje granice banków i masek, brak zapisów
do DMA/IRQ i samodzielnego włączenia silnika, dokładną parę routingu,
różnicę kodów 48 kHz w DAC i SRC, master/stereo, enable/gain/unmute,
odrębność rejestrów tonu i PCM, oba etapy `AUDIO_CON9`, kolejność
zasilania i wyłączenie analogowe przed szynami. Kompilator hosta jest
wybierany w kolejności `HOSTCC`, `HOST_CC`, `CC`, `cc`.

Oddzielny `test-audio-driver.py` wykonuje rzeczywisty kod sterownika C
z atrapami MMIO, I2C oraz ALSA. Sprawdza między innymi uporządkowanie
zapisu profilu, AFE przed włączeniem wzmacniacza, DL1 dopiero w trigger,
wyłączenie i odtworzenie stanu, obsługę błędu oraz zachowanie rejestrów
nieużywanych przez daną sesję. Testy hosta nie potwierdzają fizycznego
transportu I2C, zegarów ani próby słuchowej.

Uruchomienie testu tabel:

```sh
python3 current/payload/native/test-audio-source-profile.py
python3 current/payload/native/test-audio-driver.py
```

Na sprzęcie wynik ograniczonego testu generatora trzeba zapisać osobno
od wyniku PCM. Słyszalny generator potwierdzi odcinek generator →
SRC/SDM → ABB → wzmacniacz → głośnik. Nie potwierdzi połączenia DL1,
obsługi próbek z ALSA ani jakości i stabilności zwykłego odtwarzania.

## Diagnostyka EIO i próby bez ponownego budowania obrazu — v32.12

Log PD10 `PD10-USB-20261215-185154.log` z runtime v32.11 pokazuje
załadowany `pd10-audio-native`, `PCM_ROUTE_READY=1` oraz obecne
`pcmC0D0p`. Równocześnie test PCM kończy się `Input/output error`,
tak samo jak osobny test wzmacniacza/generatora. Komunikat panelu
o brakującym PCM był błędny: program zwracał kod 4 dla każdego błędu
konfiguracji ALSA, także EIO. Sam log nie zawierał numeru nieudanego
rejestru ani etapu; nie rozstrzyga więc między I2C, zegarem i odczytem
zwrotnym ABB/AFE. Nie przedstawiamy hipotetycznej zmiany wartości
rejestru jako ustalonej przyczyny tego EIO.

`pd10-media` rozdziela teraz wyniki:

| Kod procesu | Znaczenie |
| --- | --- |
| `4` | Brak urządzenia: ENOENT, ENODEV lub ENXIO |
| `6` | Inny błąd inicjalizacji PCM, w tym EIO; zapisany etap OPEN, HW_PARAMS, SW_PARAMS lub PREPARE |
| `5` | Błąd przesyłania próbek, odzyskiwania po XRUN albo DRAIN |
| `75` | PCM zajęte lub pierwszeństwo budzika |
| `130` | Anulowanie |

Budzik MP3 nie próbuje naprawić błędu konfiguracji lub zajętego PCM
przez natychmiastowe otwarcie tego samego urządzenia jako tonu. Błąd
dekodera nadal korzysta z istniejącego tonu awaryjnego.

Sterownik udostępnia tylko do odczytu
`/sys/bus/platform/devices/c2071000.audio-diag/audio_diagnostics`.
Zawiera numer próby, etap, pierwszy błąd, ostatni błąd podczas sprzątania,
pierwszy błąd poprzedniej próby oraz ograniczony stan cyfrowych rejestrów.
Rekord błędu podaje operację, errno, bank, offset, maskę, wartość oczekiwaną
i odczytaną. Pierwszy błąd nie ginie podczas rollbacku ani następnych
prób przy zatrzaśniętej awarii. Odczyt tego pliku nie wykonuje I2C,
nie uruchamia zegarów, nie odczytuje wyłączonego banku analogowego i nie
zapisuje rejestrów. Nie ma interfejsu do dowolnego MMIO ani zerowania
zabezpieczenia po niepotwierdzonym STOP.

Klient kontroli dopisuje te dane do wyniku `status`, testu generatora
i błędów sterowania wzmacniaczem. Program mediów dopisuje je do błędu
inicjalizacji lub transferu. Dane trafiają do istniejących, eksportowanych
plików `audio-test.txt`, `audio-hardware-test.txt` i `alarm-audio.txt`;
nie polegają na końcu `dmesg`, który w przekazanym logu zapełniały bieżące
komunikaty SDIO. Wspólny czytnik ma limit 4096 bajtów i nie podąża
za dowiązaniem symbolicznym końcowego pliku.

Próby uruchamiane na PD10 obejmują istniejący generator 500 ms przy
gain 0 oraz PCM stereo/lewy/prawy kanał. Polecenia
`pd10-media test-tone-left` i `test-tone-right` podają przez trzy sekundy
ten sam ograniczony do 20% poziom co dotychczasowy test stereo, zerując
próbki drugiego kanału. Zachowują wspólną blokadę PCM i pierwszeństwo
budzika. Nazwa kanału oznacza kanał próbek PCM; fizyczne przypisanie
do głośników płytki wymaga odsłuchu. Te warianty nie losują wartości
PMIC, regulatorów, PLL ani macierzy połączeń. Test może zakończyć się
programowo poprawnie przy ciszy, dlatego wynik odsłuchu zapisuje się
oddzielnie.

Naprawiono również rzeczywisty defekt kończenia testu: poprzednio
sterownik bezwarunkowo uznawał generator za wyłączony po zapisie
bitu 30. Teraz sprawdza jego odczyt zwrotny, zachowuje opis błędu
i blokuje dalsze uruchomienia przy niepotwierdzonym zatrzymaniu.
Kontrola DMA i wyciszenie obu kanałów pozostają obowiązkowe.
W wykonawcy profilu ewentualny zapisany czas stabilizacji przypada
przed kontrolą odczytu; obecne tabele źródłowe nadal mają opóźnienie
0 przy poszczególnych krokach — nie dodano nowych czasów ani masek.

### Dodatkowe sprawdzenie źródeł zegara i mapowania

W tej samej przypiętej rewizji GPL
`29337a97a71535fac5e0d31b5c862e2e76a7bc5b` sprawdzono:

| Źródło | Zweryfikowany fakt | SHA-256 pliku |
| --- | --- | --- |
| [mt6575_sc.c](https://github.com/4Fwolf/gs202-kernel-3.0.13/blob/29337a97a71535fac5e0d31b5c862e2e76a7bc5b/mediatek/platform/mt6575/kernel/core/mt6575_sc.c) | `sc_request_mdbus_clk` ustawia bit 25 `SC_CLK_CON` | `781b9a6a8e89f0ce53c047fc6d7565c8db4c6801ccd1148d45d4ec6e3c6bc725` |
| [mt6575_sc.h](https://github.com/4Fwolf/gs202-kernel-3.0.13/blob/29337a97a71535fac5e0d31b5c862e2e76a7bc5b/mediatek/platform/mt6575/kernel/core/include/mach/mt6575_sc.h) | `SC_CLK_CON = SLEEP_BASE + 0x300` | `1195473ca8c26bf263639a0fb4424cc21b21463421bf627795ba36c5f579b653` |
| [memory.h](https://github.com/4Fwolf/gs202-kernel-3.0.13/blob/29337a97a71535fac5e0d31b5c862e2e76a7bc5b/mediatek/platform/mt6575/kernel/core/include/mach/memory.h) | Specjalne mapowanie ABB: VA `0xfd114000` → PA `0xd1140000` | `1826d8834f3ac6750904ff60fb3199d8ac0abdcbde8e677d484c964a38db1f77` |
| [auddrv_register.c](https://github.com/4Fwolf/gs202-kernel-3.0.13/blob/29337a97a71535fac5e0d31b5c862e2e76a7bc5b/mediatek/platform/mt6575/kernel/drivers/sound/auddrv_register.c) | `Ana_Set_Reg` i `Ana_Get_Reg` żądają zegara MD bus przez `AudDrv_ANA_Clk_On` | `908cd28acd2c0e05022c693f5901f8625388a16f642344e173004cc07f339d8b` |

Adres `0xc0006300` używany już w sterowniku jest zatem `SC_CLK_CON`.
Poprawiono nazwę zmiennej i opis `AP_PLL_CON0`; adres i bit pozostały
takie same. Nie było podstaw do zgadywanej zmiany fizycznego adresu ABB
ani częstotliwości PLL.

## PD10 physical v32.12 — two register regressions and A–D test routes

`logs.tar.gz`: AFE+0x010 observed 0x1001 after enable, versus expected
0x1; AFE+0x100 remains 0 after writing bit 0. Original GPL MT6575
`auddrv_register.h:136` marks AFE_DL_SRC1_1 (0x100) reserved; the
write in `auddrv_kernel_driver.c:693,4320` is commented out and the
latter refers to MT6573 E1. Remove it from both PCM and shutdown; keep
ABB+0x100 FIFO. `LouderSPKSound:700` masks the AFE enable bit.
Preserve non-engine bits at DAC0 and verify both engine bits; tolerate
observed bit12 at idle without assuming what the bit means. All other
nonzero DAC0 bits still reject a new path. Real missing enable/STOP
and DMA movement still fail.

A is the existing bounded hardware tone; B is the default PCM with the
reserved write removed. C programs SRC2 after AFE, D waits 200 us after
AFE before programming SRC2. All wait 150 us before amplifier enable;
DL1 starts only at ALSA trigger. C/D use independent PCM device numbers
1/2 on the same card and the same exclusive driver path, not a persistent
mode. Normal MP3 and alarm use device 0. These are experimental
ordering variants, not an exact reproduction of HAL DL1-first startup.
The UI records C/D names in the existing SD observation journal.
No changes to Spotify persistence, PMIC values, PLL, SD owner or alarm
priority. Host tests cannot establish audible output.
