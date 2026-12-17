# PD10 Audio Fix v32.18

Bazą PR-a jest `078a9dd895276523897768c6168cf326900b59e2`. Kod audio
na tej bazie i na początkowej bazie `b09d213` jest identyczny
ze scalonym PR-em #26 (`17a8bc3`).

## Wyniki PD10 dla v32.17

- Macierz 0/26. D0 i D4 po sześć timeoutów, D3 i D5 po sześć
  `WRITEI EINVAL`, MP3 kod 5, budzik timeout.
- D4 dostarcza 734 IRQ w 7,83 s, czyli 93,74 Hz. Przy 48 kHz i okresie
  512 ramek oczekiwana częstość to 93,75 Hz. Zerowe `IRQ_BYTES` i
  `PERIOD_ELAPSED` nie są zgodne z 734 zdarzeniami zaliczonymi przez
  ścieżkę postępu tego samego uruchomienia. Licznik z kontrolera IRQ i
  licznik zatwierdzonych okresów opisują osobne zdarzenia.
- `WORK_QUEUED=1`, `WORK_CANCELLED=1` i `WORK_CALLS=0` opisują
  wyciszenie MT6329 anulowane przez `sync_stop`, które wycisza układ
  w kontekście procesu. Workqueue nie uczestniczyła w przekazywaniu
  okresów. Te dane nie stwierdzają awarii systemowej kolejki.
- `TIMER_CALLS_TOTAL=33` potwierdza wejścia do callbacku. Jedno
  uzbrojenie i jedno wejście w ostatniej próbie wskazują, że callback
  nie dotarł do ponownego uzbrojenia w tej próbie. Z dostępnych pól
  nie da się ustalić warunku zakończenia.
- SYSRAM odrzucił pierwsze 2048 B przy offsecie 0 i rozmiarze bufora
  8192 B. Przy kanale 0, który przekazuje ALSA 5.19 w
  `interleaved_copy`, w v32.17 zostawał warunek właściciela lub
  zatrzaśnięty błąd. Log v32.17 nie zawiera tych wartości w momencie
  odrzucenia. Zegar SYSRAM nie był sprawdzany przez dawny callback.

## Porównanie ze źródłami

Funkcje porównano w obu BSP MT6575. Ich kod służy do sprawdzania
zachowania sprzętu. Kontrakt czasu życia i powiadomień pochodzi
z ALSA 5.19 przypiętego do `9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce`.

| Funkcja BSP 3.0.13 | Zachowanie w obu źródłach | Odpowiednik i zmiana 5.19 |
| --- | --- | --- |
| `AudDrv_probe`, `AudDrv_IRQ_handler` | Rejestruje AFE level-low, odczytuje status MCU, potwierdza W1C i zlicza IRQ1 przed taskletem. | `audio_irq_prepare` zachowuje stan, polaryzację, maskę i zaprogramowany okres. `audio_irq_handler` potwierdza, zapisuje liczbę bajtów i aktualizuje wskaźnik pod jedną blokadą. Bezpośrednie `snd_pcm_period_elapsed` następuje po jej zwolnieniu. |
| `AudDrv_Do_Tasklet` | Przelicza `IRQ_CNT1 << 2` dla stereo S16, aktualizuje indeks modulo pierścień i budzi oczekujących. Niektóre gałęzie sprawdzają też `DL1_CUR`. | `pcm_irq_progress_locked` przesuwa wskaźnik o bajtowy okres D4/D5. Osobny pomiar CUR zachowuje diagnostykę DMA. Próbki CUR starsze od pełnego pierścienia nie określają liczby bajtów. |
| `AudDrv_Init_DL1_Stream`, `START_DL1_STREAM` | Wyrównanie 32 B, wybór spójnego DRAM lub `SYSRAM_AUDIO_ALLOC_TIMEOUT`, konfiguracja bufora oraz BASE i włącznie END. | `pcm_prepare` sprawdza geometrię ALSA, przygotowuje pełny tor, publikuje właściciela i rozmiar, pozostawiając DL1 do `START`. Adresy, pola i kolejność sprzętowa pochodzą z dotychczasowego portu. |
| `AudDrv_write`, `AudDrv_Reset_DL1_Stream_Buf` | Kopiuje bajty do pierścienia według indeksu zapisu, rozbija zawinięcie i zeruje bufor przy resecie. | ALSA rozbija zawinięcie przed callbackiem. `sram_copy_valid` sprawdza przygotowanego właściciela, zegary, stan błędu, kanał, rozmiar i wyrównanie. Kopia z pamięci użytkownika może usnąć przed sekcją MMIO i po powrocie sprawdza generację PREPARE. |
| `STANDBY_DL1_STREAM`, `AudDrv_DeInit_DL1_Stream` | Zatrzymuje tor i zwalnia bufor oraz zasoby pamięci. | STOP maskuje IRQ1, zatrzymuje DL1 i odbiera callbackom aktywny substream. `sync_stop` synchronizuje IRQ i timer poza blokadami. `close_path` odbiera właścicielowi SYSRAM przed wyłączeniem zegarów. |
| `AudDrv_Clk_On`, `AudDrv_ANA_Clk_On` | Oddzielne sterowanie zegarem AFE i torem analogowym. | Zachowana sekwencja CCF/ABB/AFE, SRC2, routing i PMIC. Zmienione mechanizmy nie wprowadzają nowych adresów, masek ani opóźnień sprzętowych. |

Dla D0/D3 `poll_pcm` działa z absolutnego hrtimera zegara monotonicznego,
z okresem jednego ticka. W Linux 5.19 przy `highres=off`
`run_local_timers` wywołuje `hrtimer_run_queues` z kontekstu IRQ ticka.
Callback przesuwa termin po wywołaniu ALSA, o ile strumień nadal działa.
D4/D5 używają tego timera wyłącznie jako watchdogu IRQ. Oba konteksty
powiadomień zachowują kolejność blokad wymaganą przez `pcm_lib.c`.

- [Demeterp/w732_kernel_src 7fc283d1](https://github.com/Demeterp/w732_kernel_src/blob/7fc283d1e0b00d51748c824ed7f311609211d8fe/mediatek/platform/mt6575/kernel/drivers/sound/auddrv_kernel_driver.c)
- [4Fwolf/gs202-kernel-3.0.13 29337a97](https://github.com/4Fwolf/gs202-kernel-3.0.13/blob/29337a97a71535fac5e0d31b5c862e2e76a7bc5b/mediatek/platform/mt6575/kernel/drivers/sound/auddrv_kernel_driver.c)
- [Kontrakt ALSA 5.19](https://github.com/arzam16/linux-mt6577/blob/9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce/sound/core/pcm_lib.c)
- [Obsługa niskiej rozdzielczości hrtimera w 5.19](https://github.com/arzam16/linux-mt6577/blob/9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce/kernel/time/hrtimer.c)

## Odczyt następnej próby

`PCM_CALLBACKS` rozdziela ponowne uzbrojenie, wejście po STOP,
spóźnienie timera i okresy IRQ/poll. `PERIOD_ELAPSED` liczy powroty
z wywołania ALSA. ALSA samodzielnie odrzuca wywołanie, jeżeli STOP
uprzedził jego blokadę strumienia. `WORK_CONTROL` porównuje rozpoczęte
zadania kontrolne systemowej kolejki przypisanej i nieprzypisanej do CPU.
Te callbacki nie dotykają I2C, AFE ani ALSA.

`SYSRAM_COPY_CHECK` podaje powód, kanał, właściciela OPEN, stan PREPARE,
zegar i fault. Sąsiedni `SYSRAM_COPY` podaje offset, długość, rozmiary
obu buforów i bajty zapisane przed START. Po każdym etapie macierz
dołącza te pola, stan STOP i migawkę rejestrów do
`audio-matrix-results.txt`. SD właściciel eksportuje ten plik i pełny
log na oznaczony nośnik, zachowując istniejące zasady własności SD/USB.
Testy odtwarzania i głośnika na rzeczywistym PD10 pozostają do wykonania.

## Walidacja v32.18

- GCC i Clang wykonały produkcyjny sterownik z mockami MMIO. Próby
  obejmują pełny okres SYSRAM przed START, rejestrację powodu EINVAL,
  zmianę generacji podczas kopiowania, owinięcie wskaźnika, utratę IRQ,
  potwierdzenie W1C i STOP wywołany w trakcie powiadamiania ALSA.
- GCC i Clang wykonały 37 grup testów PCM i MP3, w tym 26 etapów
  macierzy z wynikami MP3 i budzika. Test macierzy sprawdza diagnostykę
  każdego etapu i zachowuje sprawdzanie timeoutu oraz bezpiecznego STOP.
- Pełna bramka `python3 tools/pd10-quality.py` przeszła bez błędów
  pod GCC i Clang, w tym testy odczytu i eksportu wyników na SD.
- W QEMU kernel ARM 5.19 przy `HZ=100` i `highres=off` wykonał cztery
  callbacki hrtimera w kontekście hard IRQ oraz zadania obu kolejek.
  18 testów qtest modeli QEMU przeszło. Emulacja nie zawiera modelu
  toru audio PD10.
- `tools/ci-build.sh` zweryfikował sumy, BOOTIMG 4 089 856 B i SYSTEM
  536 870 912 B. `tools/ci-recovery.sh` zweryfikował sumy i układ
  pojedynczego Recovery 6 219 776 B przy limicie 6 291 456 B.
  W obu buildach raport ARM potwierdza aktywną gałąź PCM i zgodne
  sumy plików `pd10-audio-native.c` oraz `pd10-audio-transport.h`.
- Na nowszej bazie `a598b5e` Recovery z domyślną konfiguracją
  workflow ma 6 221 824 B i przeszło tę samą weryfikację.
