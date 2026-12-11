# PD10 QEMU #3: start kernela, odczyty PIO i poprawka raportowania r3

Data analizy: 2026-12-11. Baza: commit
`80d5660c3c39ee50de91156f03b997b6e829ad24` w `rocky57/Mtk`.

## Wynik dostarczonego uruchomienia

[PD10 QEMU laboratory #3](https://github.com/rocky57/Mtk/actions/runs/48740391184)
zakończył się statusem **FAIL**. Jednocześnie dostarczone logi potwierdzają
kompilację QEMU i kernela ARM, uruchomienie Linuksa/PID1, podpięcie obu
sterowników PD10 oraz cztery poprawne odczyty syntetycznych mediów.
Nie należy utożsamiać tych wyników ze statusem całego workflow ani ze
sprawdzeniem fizycznego tabletu.

Przejrzano wszystkie 27 plików z `PD10-QEMU-logs-3.zip`:

SHA-256 archiwum:
`6fdc88f7626235b829df1773f4120100a98bb19995e339fcf05a3581e45ac18e`.

| Materiał | Liczba plików | Ustalenie |
|---|---:|---|
| `qemu-configure.log`, `qemu-build.log`, `machines.txt` | 3 | QEMU zbudowany, maszyna `mt6575-pd10` dostępna; poprzedni brak deklaracji wskaźnika RAM usunięty |
| `preflight.log`, `gpt-host.log`, `msdc-host.log` | 3 | Testy źródeł i hostowych adapterów C przechodzą; nie zastępują wykonania emulatora |
| `qtest-runner-tests.log`, `runner-tests.log` | 2 | Po 11 przypadków kontrolnych runnerów PASS; są to procesy testowe, nie Linux |
| `qtest.log`, `qtest/qtest-results.json` | 2 | 17/17 testów rzeczywistych urządzeń QEMU PASS, `suite_complete=true` |
| `qtest/*.argv.json` | 7 | Polecenia startowe siedmiu instancji emulatora, przypisane do wariantów testów |
| `qtest/*.log` | 7 | We wszystkich ostrzeżenie GLib podczas zamykania; dwie odmowy DMA w `none.log` są oczekiwanym wynikiem testu |
| `kernel-build.log` | 1 | Zbudowane `zImage` i DTB; ostrzeżenia omówiono poniżej |
| `linux-boot.log` | 1 | Rzeczywisty start Linuksa/PID1 i wykonanie kontroli odczytów |
| `linux-boot.result.json` | 1 | Host odrzucił wynik z powodu brakującej pełnej linii `PD10_LAB_PID1=READY` |

## Przyczyna błędu boot gate

W `linux-boot.log`, w linii 138, występuje:

```text
PD10_LAB_PID1=READY[    0.952287][   T22] pd10-extra-mmc c1220000.mmc: MMC/SDIO CMD9 OK INT=00000100 RESP=0a4000c7 PS=01ff0000
```

PID1 pisał przez `printf()` bezpośrednio na `/dev/console`. Komunikat kernela
wtrącił się przed końcem jego linii. Host celowo rozpoznaje pełne rekordy;
połączona linia nie jest prawidłowym rekordem gotowości. Końcowy PASS dotarł,
ale bez wcześniej rozpoznanego PID1, więc poprawnie zadziałała blokada
niekompletnych wyników:

```text
reason: premature final result; guest assertions are missing
missing_assertions: [PD10_LAB_PID1=READY]
qemu_exit: 0
```

Pozostałe wyniki gościa są obecne:

```text
PD10_LAB_TIMER=PASS elapsed=0.507801
PD10_LAB_DRIVER=c1220000.mmc:pd10-extra-mmc
PD10_LAB_DRIVER=c1230000.mmc:pd10-msdc-pio
PD10_LAB_READ=MMC lba=0 bytes=512 PASS
PD10_LAB_READ=MMC lba=7936 bytes=8192 PASS
PD10_LAB_READ=SD lba=0 bytes=512 PASS
PD10_LAB_READ=SD lba=7936 bytes=8192 PASS
PD10_LAB_RESULT=PASS
```

## Zmiana r3

1. PID1 wysyła każdy wynik jednym zapisem do `/dev/kmsg`. Cały rekord jest
   ograniczony do 768 B, łącznie z priorytetem i końcem linii. Błąd formatu,
   zbyt długa wiadomość, brak kanału lub krótki zapis nie mogą prowadzić do PASS.
   `EINTR` bez zapisu pozwala ponowić cały rekord; częściowego rekordu nie
   dzielimy na kolejne komunikaty.
2. Initramfs zawiera `/dev/kmsg` (char 1:11). PID1 otwiera kanał przed
   montowaniem `/dev`, aby również niepowodzenie montowania mogło dać diagnozę.
3. Laboratoryjna linia kernela ma `printk.devkmsg=on`. Domyślny limit
   wiadomości użytkownika mógłby zgubić część krótkiej serii wyników, mimo
   pozornie udanego `write()`. To ustawienie dotyczy laboratorium.
4. Parser przyjmuje pełne rekordy zakończone LF/CRLF, opcjonalnie z dokładnie
   określonym prefiksem printk (czas i identyfikator zadania/CPU). Nadal wymaga
   wszystkich dziewięciu znaczników, w odpowiedniej relacji do pierwszego
   końcowego PASS. Uszkodzona linia z #3 pozostaje odrzucana.
5. Poprawiono parametr `panic_on_oops=1` na obsługiwany przez przypięty kernel
   `oops=panic`. Poprzedni parametr był wprost zgłoszony jako nieznany.
6. Runner qtest zatrzymuje i zbiera proces przed zamknięciem transportów,
   zgodnie z kolejnością w upstream `libqtest`. Sprawdza status zakończenia
   oraz krytyczne komunikaty GLib, także gdy testy MMIO wcześniej przeszły.
   Błąd sprzątania nie zastępuje pierwotnej przyczyny błędu testu.

Nie zmieniono modeli C, pinów QEMU/Linuksa, sterowników SD/eMMC ani ich
parametrów. `versions.json` nadal oznacza model QEMU jako r2; r3 jest
poprawką raportowania i runnerów. Pliki składające się na klucz cache
QEMU oraz ścieżka cache są zachowane. Kernel otrzymuje nowy PID1 w initramfs.

## Co dokładnie potwierdzają odczyty

Gość wykonuje `pread()` z `O_DIRECT` i sprawdza każdy bajt oczekiwanego wzorca.
Odczyt przy LBA7936 potwierdza adresowanie syntetycznej przestrzeni USER:
`7936 * 512 = 0x3e0000`. Geometria eMMC: 7 634 944 sektory po 512 B.
Model deklaruje również BOOT i RPMB w EXT_CSD, ale ich dostępu nie implementuje.

Odczyt **8192 B z eMMC nie dowodzi wykonania pojedynczego CMD18**. Bieżący
sterownik eMMC ogłasza `max_blk_count=1`; MMC core ogranicza żądania do jednego
bloku i wybiera CMD17. Log nie zawiera kompletnego śladu wszystkich komend.
SD po poprawnym CMD17 włącza próby do 16 bloków, ale sam wynik `pread()`
nie udowadnia, że cały odczyt przeszedł jednym CMD18 bez fallbacku.

Osobny qtest rzeczywiście sprawdza CMD17, CMD18 i jawny CMD12 w **modelu**
kontrolera i karty dla obu nośników. Są to dwa różne zakresy weryfikacji.
Log gościa pochodzi z syntetycznych mediów i stałych providerów clock/regulator;
nie rozstrzyga zasilania, pinmux, poziomów napięć, zboczy ani rzeczywistej karty.

Wi-Fi MT6620, Bluetooth i SGX/3D nie mają modeli w tej maszynie. To uruchomienie
nie testuje tych urządzeń ani produkcyjnego Recovery na fizycznym PD10.

## Pozostałe ostrzeżenia

- `card lacks mandatory switch function` pochodzi z uproszczonego profilu
  syntetycznej karty SD. Nie jest dowodem błędu CRC lub timeoutu na tablecie.
- `blk_queue_max_hw_sectors` / `blk_queue_max_segment_size` sygnalizują minima
  warstwy blokowej wobec małych limitów PIO; powyższe odczyty przeszły.
- Ostrzeżenia kompilatora w starym kernelu (ARM `memory.h`, `workqueue.c`),
  konflikt wyboru optymalizacji oraz ostrzeżenia linkera GNU-stack/RWX
  pozostają w pełnym logu. Nie zatrzymały tego builda ani nie są przyczyną
  brakującego rekordu. Poprawka raportowania nie zmienia tych fragmentów.
- Ostrzeżenia `g_timer_elapsed(NULL)` były błędem zamykania procesu, a nie
  wynikiem testu karty; poprawka usuwa przyczynę w kolejności sprzątania.

## Weryfikacja poprawki i następny build

Testy runnera obejmują oryginalną sklejoną linię jako przypadek FAIL,
prawidłowe prefiksy printk, fragmentację odczytu, urwane rekordy, niepełny
zestaw wyników, przedwczesny PASS, panic i timeout. Emiter C ma testy na
rzeczywistym kodzie pomocniczym, bez wykonywania hostowych mount/reboot.
Testy zamykania qtest obejmują kolejność operacji i zgłaszanie błędów.
Wykonano lokalnie 24 testy procesu runnera Linux, 9 testów emitera C,
7 grup sprawdzeń sprzątania qtest oraz kontrolę źródeł — PASS.
Rozszerzone 15 przypadków procesu z socketami nie mogło wykonać się lokalnie
(`socket(AF_UNIX)` zwraca `EPERM`); pozostają obowiązkowe w Actions.
Szczegóły wykonania znajdują się w `validation.json`.

Pełny ARM build i QEMU z nowym PID1 wymagają nowego Actions. Wynik #3 nie
jest przepisywany na PASS. Publikacja `PD10-QEMU-lab-N` nadal wymaga przejścia
qtest i kompletnego boot gate; `PD10-QEMU-logs-N` jest zachowywany po błędzie.

## Źródła

- [Dokładny commit uruchomienia #3](https://github.com/rocky57/Mtk/commit/80d5660c3c39ee50de91156f03b997b6e829ad24).
- Dostarczone `PD10-QEMU-logs-3.zip`, szczególnie `linux-boot.log`,
  `linux-boot.result.json`, `qtest/qtest-results.json` i siedem logów procesu.
- [Przypięty Linux: obsługa `/dev/kmsg` i `printk.devkmsg`](https://github.com/arzam16/linux-mt6577/blob/9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce/kernel/printk/printk.c).
- [Przypięty Linux: `oops=panic`](https://github.com/arzam16/linux-mt6577/blob/9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce/kernel/panic.c).
- [Przypięty Linux: dzielenie transferów MMC](https://github.com/arzam16/linux-mt6577/blob/9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce/drivers/mmc/core/block.c).
- [QEMU `qtest_quit()`: najpierw proces, potem transporty](https://github.com/qemu/qemu/blob/f8b2f64e2336a28bf0d50b6ef8a7d8c013e9bcf3/tests/qtest/libqtest.c).
- [QEMU: zdarzenie zamknięcia qtest](https://github.com/qemu/qemu/blob/f8b2f64e2336a28bf0d50b6ef8a7d8c013e9bcf3/system/qtest.c)
  i [zamykanie socketu](https://github.com/qemu/qemu/blob/f8b2f64e2336a28bf0d50b6ef8a7d8c013e9bcf3/chardev/char-socket.c).
