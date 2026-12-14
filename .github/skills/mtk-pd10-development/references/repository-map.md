# Mapa repozytorium Mtk / PD10

Mapa sprawdzona na bazie commita
`dd81dea2946f86de0695d1d9f03ccc94d87c079a` z 14 grudnia 2026.
Przy użyciu porównaj ją z aktualnym drzewem. Pełne ścieżki zaczynające się
od `current/`, `tools/`, `docs/`, `emulation/`, `.github/`, `history/`,
`ports-archive/` lub `build-assets/` licz od katalogu głównego repozytorium.
Skróty `module/`, `network/`, `radio/`, `home/` i `nanonet/` licz od
`current/payload/`. Pojedyncze nazwy plików odnoszą się do katalogu
wskazanego w danym wierszu tabeli; `build-*.sh`, `Prepare-PD10-photos.py`
i `STOCK-EVIDENCE.txt` leżą bezpośrednio w `current/payload/`.

## Kontekst

Projekt dotyczy tabletu PD10 `yecon75_tb_ics`, SoC MT6575, ARMv7.
Łączy port Linux 5.19, sterowniki i glue MediaTek, lekki natywny interfejs
Nano Home, procesy shellowe i narzędzia budowania w Pythonie/Bash.
Oryginalny kernel MT6575 3.0.13 oraz dostępne źródła vendor są materiałem
do porównań; źródła przypięte w builderze określają konkretną bazę kompilacji.
Paczka `iDn7_20121123.rar` dostarczona do analizy 2026-12-14 jest firmware
ROM-em, nie pełnym drzewem źródeł Androida. Jej `build.prop` identyfikuje
Digma iDn7 / `yecon75_tb_ics`, MT6575, Android 4.0.4; zawiera kernel 3.0.13
i skompilowany audio HAL. Rozpakowany kernel ma inny hash niż wcześniejszy
stock evidence, więc traktuj go jako osobny wariant do czasu porównania.

## Gdzie pracować

| Obszar | Ścieżki do odczytu i edycji |
| --- | --- |
| Aktywny system | `current/payload/`, główny `init`, `rebuild.sh`, `prepare.py`, `unified.dts` |
| Sterowniki kernela | `current/payload/module/`, `module/Makefile`; m.in. `pd10-extra-mmc.c`, `pd10-msdc-pio.c`, `pd10-audio-native.c`, `pd10-mt6620-hif.c` |
| eMMC i stage0 | `current/payload/emmc/`: `stage.c`, `init`, `layout.h`, `make-stage0.py`, `make-system.py`, `pack-normal.py` |
| Kontrakt adresowania/zapisu | `current/payload/module/pd10-emmc-layout.h`, `current/payload/module/pd10-emmc-state.h`, `current/payload/module/pd10-read-policy.h`, `current/payload/module/pd10-dma-policy.h` |
| USB i własność SD | `current/payload/storage/pd10-musb.c`, `current/payload/usb-storage.sh`, `current/payload/media-worker.sh` |
| WLAN MT6620 | `current/payload/network/mt6620/`, `network/wifi-service.sh`, `network/kernel-network.sh`, `network/dhcp-event.sh` |
| Radio WMT/STP/HCI | `current/payload/radio/pd10-wmt.c`, `radio/stp-runtime.h` i moduł HIF |
| Interfejs na tablecie | `current/payload/home/nano-home.c`, pliki nagłówkowe w `home/` |
| Panel LAN, kalendarz i Cast | `current/payload/nanonet/nano-net.c`, `nanonet/tls.h`, `build-nanonet.sh` |
| Zdjęcia i PCM | `current/payload/media/`, `build-media.sh`, `build-mpg123-static.sh`, `Prepare-PD10-photos.py` |
| Audio — dowody i profil | `current/payload/native/`, moduły `pd10-audio-*`, `STOCK-EVIDENCE.txt`; dla ROM-u offline analizuj selektywnie kernel oraz `/system/lib/libaudio.primary.default.so` i audio policy |
| Status sterowników/GPU | `current/payload/gpu/drivers.json`, `pd10-driver-status.sh`, audyty w `docs/` |
| Obraz Recovery | `current/payload/image/`, `tools/ci-recovery.sh`, `tools/verify-recovery.py` |
| Wrapper i metadane | `current/wrapper.sh.in`, `current/snapshot.json`, `tools/repack.py` |
| Cache/builder/CI | `current/payload/cache/`, `current/payload/Dockerfile*`, `tools/ci-*.sh`, `.github/workflows/` |
| Laboratorium QEMU | `emulation/qemu/`: modele `overlay/`, guest `guest/`, testy `tests/` |
| Kontekst i porównania | `docs/`, `history/`, `ports-archive/` |
| Niezmienne zasoby builda | `build-assets/` i `build-assets/manifest.json`; weryfikuj hashe |

Nie zaczynaj globalnego wyszukiwania od tysięcy plików historycznych.
Najpierw ogranicz `rg` do aktywnego podsystemu; historię wybierz celowo.

## Wersje i stan funkcji

W tej bazie istnieją równocześnie nazwy wrapperów/artefaktów `v32.6`,
metadane `runtime_revision: v32.6-r1` i opis Nano Home `v32.7`.
Zobacz `docs/NANO-HOME-v32.7.md` oraz aktualne `rebuild.sh` i `init`.
Nie poprawiaj tego globalnym zastępowaniem tekstu: ścieżki CI/cache mają
własne kontrakty. Dla zmiany wersji prześledź wszystkie zależności.

Użytkownik może mieć lokalnie dalsze zmiany z updatera, których nie ma
w `origin/main`. Log błędu opisuje tę lokalną wersję, niekoniecznie stan
gałęzi zdalnej. Przy resume zachowaj pełny diff i markery aktualizacji.

Dokumenty `docs/RUNTIME-REVIEW-*.md`, audyty sterowników i historyczne
raporty walidacji są dowodami z konkretnej rewizji, a nie deklaracją
dzisiejszego stanu. Weryfikuj wyniki CI dla badanego commita.

## Kontrakty, które trzeba prześledzić

- **eMMC:** odróżniaj adresy scatter, stockowego MBR i surowego USER.
  Mapowanie wynika z ważnego EXT_CSD i geometrii; stage0 sprawdza MBR/EBR
  oraz tożsamość SYSTEM przed użyciem stanu. Zachowuj limity zapisu,
  UUID, kontrolę readback i tryb bezpieczny po błędzie.
- **SD/USB:** lokalny czytnik multimediów, benchmark i USB mass storage
  muszą przestrzegać protokołu własności. Marker/zgoda na zapis nie
  daje zgody na równoczesny dostęp ani na zapis poza dozwolonym zakresem.
- **MT6620:** samo wykrycie karty SDIO lub załadowanie firmware nie dowodzi
  skanowania, WPA2, DHCP ani transmisji. Użytkownik potwierdził 2026-12-14,
  że Wi‑Fi działa na jego urządzeniu; nie podał jednak rewizji obrazu ani
  logu startu, więc jest to potwierdzenie użytkownika dla testowanej
  konfiguracji, nie wynik niezależnego pomiaru ani dowód automatycznego
  połączenia po restarcie. Sprawdzaj WMT/STP, ownership, IRQ, błędy, bufory,
  cfg80211/nl80211 i użytkowy serwis sieci. Przy trwałym overlay eMMC profil
  WPA jest zapisywany jako root-only `/etc/pd10-wpa.conf`; Recovery/RAM
  pozostaje nietrwały. Plik nie jest szyfrowany; nie eksportuj go i nie
  umieszczaj poświadczeń w logach.
- **GPU/audio:** framebuffer i G2D nie potwierdzają SGX531/EGL/GLES.
  ALSA widoczna w systemie nie potwierdza analogowego toru głośnika.
  Zachowuj kwalifikację profilu audio i dowody z urządzenia. Stockowy HAL
  z ROM-u iDn7 udostępnia symbole routingu/analogu, m.in. `EnableSpeaker`,
  `ForceSpeaker`, `SetAnalogGain`, `doModeRouting` i `AnalogAFE_Open`;
  są one materiałem do analizy statycznej, nie dowodem pracy głośnika PD10.
- **Recovery/eMMC:** Recovery działa z RAM; normalny BOOT korzysta z SYSTEM
  i opcjonalnego trwałego stanu. Nie przepisuj instrukcji flashowania
  między trybami. Recovery ma limit 6 291 456 bajtów.
- **Nano Home:** stan zapisany w RAM, plik na SD i trwałe ustawienia eMMC
  mają różną trwałość. Kalendarz/Cast mają własne ograniczenia opisane
  w aktualnych źródłach i raporcie Nano Home.

Pełne zakresy portów sprawdzaj w `docs/DRIVER-STATUS-v32.6.md`,
`docs/STORAGE-AUDIT-v32.6.md`, `docs/WIRELESS-AUDIT-v32.6.md`
i `docs/GPU-AUDIT-v32.6.md`, porównując je z nowszym kodem.
