# PD10 MT6575 · audyt sterowników v32.5

**Werdykt:** LCD, dotyk, G2D i podstawowe USB/SD działały na wcześniejszych obrazach. Obecny bloker to start z eMMC. Wi‑Fi oraz dźwięk mają kod, ale nie mają potwierdzenia działania od początku do końca. Kompilacja ARM 5.19 jest potwierdzona dla v32.2, nie dla v32.5. Zaliczone testy lokalne v32.5 nie zastępują testu na tablecie.

Zakres: moduły bazowe i dokładane do obrazu, węzły Device Tree, kod inicjalizacji oraz bloki sprzętowe widoczne w diagnostyce fabrycznego Androida. Nie jest to inwentaryzacja wszystkich ogólnych modułów Linuksa ani pełna rekonstrukcja nieodzyskanego BSP producenta.

| Blok / sterownik | Co sprawdziłem | Co pozostaje |
|---|---|---|
| CPU ARMv7, RAM, timery, przerwania rdzenia, UART konsoli | Baza Linux 5.19 uruchamiała Nano Home i produkowała logi | Ponowny test po przejściu na zwykły BOOTIMG + SYSTEM |
| Zegary MT6575, GPIO, EINT, I²C | Zachowane i ładowane osobno; LCD, dotyk, I²C i dostęp do radia dają dowód działania części ścieżek | Brak pełnego pokrycia pinów, IRQ i stanów zasilania; sprawdzić konsolę i podsystemy w v32.5 |
| LCD / framebuffer / podświetlenie PWM | LCD i Nano Home działały; inicjalizacja PWM jest w bazie panelu | Regulacja jasności, wygaszanie i poprawne wybudzanie niepotwierdzone |
| GT827 | Użytkownik potwierdził kalibrację na wcześniejszym obrazie; driver i IRQ w obrazie | Sprawdzić brak regresji i zachowanie po wybudzeniu |
| G2D 2D | Log z tabletu: COPY i BLEND PASS; renderer ma fallback CPU | G2D nie jest sterownikiem PowerVR ani dowodem działania 3D |
| eMMC MSDC0 | W v30.16 fizyczny odczyt 512 B w PIO PASS; w v31.2 szeroka magistrala i DMA błędne (CMD6/CMD18, -84); odzyskany nowszy obraz zatrzymywał się przy SYSTEM | Zweryfikować pełny odczyt i montowanie SquashFS w v32.5; potem trwały stan ext4 po restarcie. Szeroka magistrala i DMA zostają eksperymentalne |
| microSD MSDC1 i regulator MT6329 | Odczyt FAT oraz eksport do PC już widziane. Transfer wolny; v30.17 regresja USB/SD zgłoszona przez użytkownika | Pokaz JPEG, bezpieczny cykl PC RW → odłączenie → lokalny odczyt, pomiar transferu. Wielosektorowe odczyty PIO są w źródłach; MSDC1 DMA brak |
| USB PHY / MUSB / CDC ACM / Mass Storage | Konfiguracja urządzenia i logi CDC działały; w v31.2 full-speed i zgłoszony eksport RW, niezależnie od potwierdzenia zapisu przez host | W v32.5 potwierdzić negocjację high-speed i kopiowanie z kontrolą sum. OTG/host i zasilanie VBUS nieprzeniesione |
| MT6620: WMT, UART, MSDC3/SDIO, WLAN | Log z v31.2: WMT widzi HVR 8a11, przerywa inicjalizację przed startem SDIO. Mapowanie E4 jest poprawione w późniejszym kodzie. Log v32.2 potwierdza linkowanie wlan_mt6620.ko; firmware, WPA i DHCP są przewidziane w obrazie | Sprawdzić WMT ACK → enumeracja SDIO → faktyczny interfejs → skan → WPA2 → DHCP/DNS i ruch. Zweryfikować fabryczne NVRAM/kalibrację, jeśli zgłosi problem. Reakcja na przerwania SDIO nadal oparta o polling, brak pełnego sprzętowego DAT1/EINT |
| Audio AFE / MT6329 / ALSA | Prawdziwy test tabletu potwierdził ruch DMA i STOP, ale na cichym buforze. Kod ALSA odtwarza na głośnik DL1 tylko po dołączeniu zweryfikowanego profilu z aktywnego fabrycznego PCM; bez niego obraz zostaje przy diagnostyce. Dekoder MP3 to oddzielny program | Potwierdzić obecność profilu w konkretnej kompilacji, urządzenie PCM i słyszalny MP3. Słuchawki, mikrofon i nagrywanie nieprzeniesione |
| RTC i 32 kHz | Licznik sprzętowy odpowiadał; późniejszy log ma „RTC INVALID”. Kod Linux rejestruje klasę RTC, ma odczyt/zapis czasu. W aktualnym DT brak nazwanego IRQ „rtc”, więc kod wyłącza funkcję alarmu | Prawidłowa data po restarcie/odcięciu zasilania, synchronizacja po Wi‑Fi; dopiero potem alarm/wake |
| Przyciski KPD | Moduł ma polling i surowe zdarzenia MSC_SCAN. DT nie ma „yecon,keycodes”, więc nie ma fabrycznego mapowania na zdarzenia KEY_* | Zebrać kody fizycznych przycisków, zmapować poziom głośności/power tam, gdzie sprzęt je zgłasza; mapowanie wake/IRQ osobno |
| BMA250 | Log potwierdza ID 0x03 i próbki XYZ, kod udostępnia IIO | Skalibrować osie, obrót UI i zachowanie po uśpieniu |
| AUXADC | Sterownik IIO i ładowanie modułu widoczne | Potwierdzić wartości względem znanych pomiarów i mapę kanałów; nie traktować go jako gotowego fuel gauge |
| PMIC MT6329, bateria, NCP1851 | Działają wybrane funkcje regulatora i odczyty statusu; log pokazał telemetrię NCP1851, nie fizyczny prąd ładowania | Pełny fuel gauge, stabilna praca pod zasilaniem, kalibracja procentu/temperatury i zarządzanie ładowaniem |
| Watchdog | Sterownik obecny i ładowany, ale węzeł sprzętowy domyślnie wyłączony, wymaga PD10_WDT_ENABLE | Dopiero osobny kontrolowany test resetu; nie blokuje podstawowego obrazu |
| Kamery OV2659 / OV7675, ISP | Aktualny kod to tylko próba odczytu ID przez I²C. W logu oba kończą się timeoutem -110, z wyłączonymi liniami zasilania/MCLK. Nie potwierdza to obecności obu sensorów | Ustalić rzeczywisty sensor i sekwencję zasilania/resetu/MCLK; wdrożyć sensor, ISP i streaming V4L2 |
| PowerVR SGX 3D, M4U/IOMMU | Fabryczny Android ładował pvrsrvkm i mt6575_m4u; brak pełnego portu w aktualnym obrazie | Osobny port i weryfikacja ABI; nie włączać starej zawieszającej próby SGX |
| Sprzętowe kodeki wideo, JPEG | Fabryczny moduł Vcodec widoczny; w Nano JPEG jest programowy, sprzętowego dekodera nie ma | V4L2/firmware, bufory i domeny zasilania. Nie jest to warunek MP3 ani zdjęć JPEG |
| Bluetooth, GPS i FM | W stocku widać moduły STP BT/GPS/FM; sam moduł nie dowodzi obecności anteny/części radiowej. W porcie WMT bootstrap i opcjonalny jednorazowy test HCI, nie ciągły transport | Pełne STP, BlueZ HCI i potwierdzenie funkcji GPS/FM na tej płycie |
| Modem 3G / CCCI / CCMNI | Moduły CCCI/CCMNI są w diagnostyce Androida; brak odpowiednika w aktualnym porcie | Zweryfikować faktyczne wyposażenie i uruchomić modem, jeśli ma być obsługiwany |
| HDMI, inne warianty sprzętu | Niepotwierdzony nadajnik i okablowanie; brak działającej ścieżki w Device Tree | Najpierw potwierdzić, czy ten egzemplarz ma dany blok/wyjście |
| CPUfreq/CPUidle, thermal, suspend/resume | Brak kompletnego portu w sprawdzonym obrazie | Oddzielna praca nad tabelami częstotliwości i napięć, czujnikami, stanami uśpienia i IRQ wybudzania |

## Kolejność zamknięcia

1. **Jedna kompilacja v32.5:** ARM + oba artefakty; sprawdzić obecność profilu audio i wynik pakowania. Następnie normalny start do Nano Home i powtórzenie po restarcie; jeśli start stoi, najpierw ustalić dokładny błąd eMMC/SYSTEM, bez włączania DMA na próbę.
2. **Jedna sesja na tym samym obrazie:** Wi‑Fi do internetu, USB z kopiowaniem i weryfikacją sumy pliku, słyszalne MP3 ze SD oraz brak regresji dotyku/G2D. To kryteria używalnego PD10, a nie liczba załadowanych modułów.
3. **Po tym:** trwały zapis, bateria i ładowanie, RTC, przyciski i obrót. Kamera, BT, modem, GPU i sprzętowe wideo są osobnymi portami, nie brakującymi opcjami w configu.

## Podstawa oceny

- Źródła osadzone w `Patch-PD10-v32.5-unified-Manjaro.sh`, SHA-256 `b1b05a269d2107b2ac591b912ef0029ca5a3c3520bb323e603c0cadd88ebaf34`. Sprawdzone m.in. `module/Makefile`, `unified.dts`, bazowe DTS, `prepare.py`, `init`, `emmc/init`, `rebuild.sh` oraz źródła odpowiednich modułów.
- Logi z PD10: `PD10-USB-20261210-104341.log` (v30.16), `PD10-USB-20261210-231853.log` (v31.2).
- Fabryczny Android 3.0.13: `TabletOS-Nano-PD10-20261209-082329-wYxEOS.zip`, szczególnie lista modułów, urządzenia, przerwania i sprzętowy log kernela.
- `build-v32.2-unified.log`: rzeczywisty build ARM; log kończy się błędem pakowania SYSTEM, nie błędem kompilatora.
- Raport nie zawiera danych identyfikujących sieci ani pełnych surowych logów urządzenia.
