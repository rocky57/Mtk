# PD10 Audio Fix v32.17

Baza `e9625e7269ff3e1d86fc43132bf83bc73292efc6` zawiera scalony PR #25.
Port używa Linux 5.19 `9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce`.

## D4 i D5

Na PD10 v32.16 D4 zliczył 734 IRQ w 7,8298 s i 428 IRQ w 4,5706 s,
blisko 93,75 Hz oczekiwanych przy 48 kHz i okresie 512 ramek.
`IRQ_FAILED=0` i `PERIOD_ELAPSED=0`. Sprzęt potwierdza w ten sposób
źródło zdarzeń IRQ1. Pomiar słyszalności i zawartości próbek pozostaje
osobnym testem.

Ścieżka v32.16 już dochodziła do `pcm_progress` bez workqueue, ale
zawiadamiała ALSA dopiero po zebraniu całego okresu z zaakceptowanych
delt `DL1_CUR`. Każde potwierdzone IRQ1 teraz przesuwa wskaźnik ALSA
o zweryfikowany okres z `IRQ_CNT1`, modulo rozmiar pierścienia.
`snd_pcm_period_elapsed` działa w kontekście IRQ po zwolnieniu blokad
sterownika. Takie użycie i ponowne wejście przez `pointer` opisuje
`sound/core/pcm_lib.c` w 5.19.

Oba BSP MT6575 w `AudDrv_IRQ_handler` potwierdzają status przez W1C
i zliczają IRQ1. `AudDrv_Do_Tasklet` traktuje `IRQ_CNT1 << 2` jako
liczbę bajtów okresu stereo S16. `AudDrv_Init_DL1_Stream` używa bufora
coherent DMA albo `SYSRAM_AUDIO_ALLOC_TIMEOUT` z wyrównaniem 32 B.
`AudDrv_Clk_On` i `AudDrv_ANA_Clk_On` uzasadniają istniejące zegary.
v32.17 zachowuje adresy, bity, polaryzację, analog, SRC2 i routing.

- [Demeterp/w732_kernel_src 7fc283d1](https://github.com/Demeterp/w732_kernel_src/blob/7fc283d1e0b00d51748c824ed7f311609211d8fe/mediatek/platform/mt6575/kernel/drivers/sound/auddrv_kernel_driver.c)
- [4Fwolf/gs202-kernel-3.0.13 29337a97](https://github.com/4Fwolf/gs202-kernel-3.0.13/blob/29337a97a71535fac5e0d31b5c862e2e76a7bc5b/mediatek/platform/mt6575/kernel/drivers/sound/auddrv_kernel_driver.c)
- [Kontrakt ALSA 5.19](https://github.com/arzam16/linux-mt6577/blob/9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce/sound/core/pcm_lib.c)

`IRQ_BYTES` wynika z liczby obsłużonych IRQ, a `OBSERVED_BYTES`
wyłącznie z obserwacji CUR. CUR spoza pierścienia, bez ruchu lub
chwilowo opóźniony nie blokuje przejścia ALSA w D4/D5. Watchdog nadal
zatrzymuje strumień po utracie zdarzeń. D0/D3 nadal raportują pozycję z CUR.

## D0 i D3

`WORK_CALLS` liczył tylko odroczone wyciszenie. ALSA może je anulować
w `sync_stop` i wyciszyć wzmacniacz synchronicznie. Nowe
`WORK_QUEUED`, `WORK_CANCELLED` oraz liczniki łączne rozróżniają te
przypadki. Timer ma jawny termin w przyszłości (`jiffies + 1`).
`TIMER_ARMS`, `TIMER_EXPIRES` i liczniki na wejściu do callbacku
pomagają odróżnić brak uzbrojenia, brak dostarczenia i wyzerowanie
statystyk przez kolejne PREPARE. Przyczyna braku callbacków D0 na
urządzeniu pozostaje do potwierdzenia.

ALSA 5.19 w `interleaved_copy` przekazuje kanał 0 oraz offset i
długość w bajtach. Pierwsze kopiowanie poprzedza automatyczny START.
Rozmiar bufora z HW_PARAMS zostaje sprawdzony z geometrią ALSA w
PREPARE. Po udanym PREPARE sterownik publikuje rozmiar przygotowanego
pierścienia SYSRAM. Kopia używa tej granicy, wyrównania do ramki 4 B
i nie wymaga uruchomienia AFE. `SYSRAM_COPY` zapisuje próby, odrzucenia,
offset, rozmiar i liczbę bajtów zapisanych przed START, również przy
`LAST_ACTIVE_VALID=0`. Z samego errno 22 v32.16 nie da się ustalić,
czy zostało zwrócone przez callback, czy wcześniej przez ALSA.

## Macierz i SD

Macierz zaczyna od 440 Hz w kolejności D4, D5, D3, D0. Kolejne sygnały
używają tej samej kolejności. Każdy wynik trafia od razu do krótkiego
`audio-matrix-results.txt` w RAM, obok pełnego logu diagnostyki.
Dotychczasowy worker eksportuje oba pliki na oznaczoną kartę, gdy
może ją bezpiecznie przejąć. Limit pełnego logu nie obcina rejestru
wyników etapów.

## Walidacja

- GCC i Clang wykonały produkcyjny sterownik z mockami MMIO. Scenariusze
  obejmują PREPARE, WRITEI z offsetami bajtowymi przed START, START, IRQ1,
  zawijanie pozycji ALSA i STOP. D4 zgłosił okres przy `CUR=0` i przy
  zerowych licznikach timera i workqueue. Testy pokrywają także watchdog
  i odrzucanie kopii po zamknięciu pierścienia.
- Testy macierzy GCC/Clang sprawdziły kolejność pierwszych czterech
  etapów, rejestr wyników, timeout i przerwanie. Test SD zweryfikował
  snapshot obu logów i dotychczasowe warunki własności nośnika.
- DTC i fdtget potwierdziły SPI91 level-low oraz wyłączony TWD.
  Produkcyjny obiekt audio skompilowano dla ARM z `-Werror`.
  Testy pakera użyły syntetycznego BOOTIMG/SYSTEM ze stanem ext4
  i sprawdziły granicę 6 MiB dla Recovery.
- Pełna bramka `tools/pd10-quality.py` wykonała testy obu kompilatorów.
  Zbiorczy test NanoNet GCC przerwał limit 300 s. Pięć niedokończonych
  przypadków przeszło w osobnym przebiegu GCC. Test stock evidence
  przeszedł po przeniesieniu katalogu tymczasowego do `/dev/shm`.
  Pełny przebieg NanoNet Clang oraz pozostałe pozycje bramki przeszły.
- Zbudowano kernel ARM 5.19 z ALSA i zlinkowano
  `pd10-audio-native.ko` z `-Werror` oraz realnym `Module.symvers`.
  Laboratoryjny `zImage` ma 3 192 488 B i przeszedł start QEMU.
  Model QEMU nie weryfikuje audio MT6575.
- Przeszedł `--self-test` wrappera Recovery oraz oba produkcyjne buildy
  ARM v32.17 z aktywnym sterownikiem audio. `tools/ci-build.sh`
  zweryfikował sumy, BOOTIMG 4 089 856 B i SYSTEM 536 870 912 B ze
  stanem ext4. `tools/ci-recovery.sh` zweryfikował sumy i układ
  pojedynczego obrazu 6 211 584 B, czyli 79 872 B poniżej limitu.
  Fizyczne odtwarzanie v32.17 na PD10 pozostaje do sprawdzenia.
