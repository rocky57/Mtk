# Walidacja v32.6 — wykonane sprawdzenia i ich granice

Data: 2026-12-11. Źródła audytowano względem zachowanej paczki v32.4.3,
przeglądu v32.5, wszystkich dostępnych logów i przypiętych źródeł upstream.
Wynik dotyczy kandydata źródłowego v32.6.

## Pełny samodzielny skrypt

Z publicznych źródeł zrekonstruowano dokładny payload przez `tools/repack.py`.
Następujące wywołanie zakończyło się **exit 0 / PASS**:

```bash
PD10_IMAGE_MODE=recovery PD10_BT_ENABLE=1 bash Patch-PD10-v32.6-unified-Manjaro.sh --self-test
```

Sprawdza ono również integralność wbudowanego payloadu. Wcześniejszy pełny
przebieg domyślnego wariantu eMMC też przeszedł; końcowy przebieg sprawdza
finalny payload wraz z poprawkami FW_MSG, BSSID i rejestracji statusu.
Pełny log finalnego wywołania zachowano w prywatnym backupie jako
`host-tests/v32.6/self-test-v32.6-final.log`.

SHA-256 końcowego samodzielnego skryptu:

```text
122b2e9e2c8abcb2c4adfc16a16da6a3d1bfad238810910c15eca85289c6e091  Patch-PD10-v32.6-unified-Manjaro.sh
```

## Sprawdzone obszary

| Obszar | Co rzeczywiście uruchomiono |
| --- | --- |
| eMMC — geometria | Rzeczywisty dekoder EXT_CSD i ścisły parser 11 pól; inne RPMB, nieprawidłowa pojemność/revision/GP/USER, przepełnienia i duplikaty. |
| Stage0 | Skompilowany kod `stage.c` czyta MBR/EBR2/SquashFS z pliku sparse pod dynamicznym raw LBA; zły początek, rozmiar i sygnatura są odrzucane. To syntetyczny układ, nie zrzut sektorów PD10. |
| Zapis eMMC | Polityka zakresów porównana z niezależnym wyliczeniem 64-bitowym w 140 378 112 kombinacjach; scratch read/write/readback/restore na zwykłym pliku. Nie wykonano zapisu eMMC urządzenia. |
| MMC/SD | Rzeczywiste funkcje C obu hostów w modelu MMIO: późny CRC po FIFO/idle, timeout, krótki transfer, ogon bajtowy, CMD7 R1b oraz świeży CMD8 w oldcard recovery. |
| STP/HCI | 12 scenariuszy wykonujących rzeczywisty runtime C: dwukierunkowe pakiety, fragmentacja, ACL/SCO, sekwencje, ACK/retry, CRC, INFO/assert i utrata HCI. |
| Bootstrap WMT | 9 scenariuszy PTY: E3/E4/E6, błędna identyfikacja, odmowa patcha, CRC, ciągły serwis, brak VHCI; INFO również podczas inicjalizacji. |
| Wi-Fi | Skompilowany rzeczywisty callback cfg80211 z modelem OID: EBUSY przed zmianą kluczy, błędy, WPA2, SSID+BSSID, completion; 6 testów runtime WPA/DHCP i istniejące testy portu. |
| Sterowniki | 13 bieżących modułów Kbuild i 17 modułów base/extra mają opis; status odróżnia framebuffer, G2D, obecność modułu/bibliotek i renderowanie 3D. |
| Cache | Powtórne użycie, zmiana wejść, korupcja wyniku, retry po błędzie, niezależność eMMC/Recovery i niezmienność bazy. Test cache uruchomiono także przy zewnętrznym PD10_IMAGE_MODE=recovery. |
| Obrazy | Manifesty, newc/mode/symlink, XZ round-trip i model granicy 6 MiB; oryginalny szablon MTK sprawdzony prawdziwym parserem nagłówka i SHA1. Ten szablon jest fixture, nie nowo zbudowanym v32.6. |
| Actions | `python3 tools/test-ci.py`: routing dwóch workflow, publiczne assety i ich hashe, jeden IMG w artefakcie Recovery; zły i za duży obraz odrzucony. |
| Integracja | Składnia shell, rootfs/module wiring, STP start przed SDIO, blokada równoległego buildera i brak odziedziczonego locka. |

## Co pozostało niewykonane

- **Nowy pełny build ARM 5.19**: brak działającego toolchainu ARM i Podmana
  w tym środowisku. Przypięte źródła odczytano do analizy; nie uruchomiono
  pełnego budowania wszystkich translation units vendora.
- **Solver Kconfig `conf`**: niedostępny lokalnie. Helper i gate BT=0/1 są
  sprawdzone; rzeczywisty `olddefconfig` i kontrola jego wyniku pozostają
  obowiązkowe w buildzie docelowym.
- **Prawdziwe SquashFS/ext4**: narzędzia filesystem nieobecne tutaj.
  Syntetyczne obrazy i parsery przeszły; tworzenie, kontrola fs i odczyt
  zwrotny obrazu są obowiązkowe podczas normalnego builda Manjaro/Actions.
- **DTB ARM**: lokalne testy sprawdzają wiring i weryfikator na fixture;
  docelowy preprocessor/dtc jest wywoływany dopiero przez właściwy build.
- **Rozmiar nowego pełnego Recovery**: nieustalony. Twardy limit wynosi
  6 291 456 B, a ewentualny overflow kończy build. Dawne 4 073 472 B w logu
  v32.2 dotyczy minimalnego BOOTIMG z runtime w SYSTEM, nie pełnego Recovery.
- **Urządzenie**: brak nowego bootu, potwierdzenia SYSTEM i eMMC state,
  transferów SD z checksum, WPA2/IP, parowania BT, głośnika lub SGX531 3D.

Komunikaty SKIP z negatywnych fixture resolvera audio oznaczają celowo
nieistniejące/nieprawidłowe wejścia testowe; ich zachowanie jest sprawdzane.
Nie należy mylić ich z brakującymi narzędziami wymienionymi powyżej.

## Niezależny przegląd

Równoległy review storage/radia/diagnostyki wykrył i usunął dodatkowo:

- brak ogólnego `R1_STATUS()` przy potwierdzaniu CMD6 PART_CONFIG;
- błędne traktowanie firmware INFO jako zwykłych sekwencjonowanych ramek STP;
- ignorowanie BSSID przy jednoczesnym SSID;
- brak odświeżenia pasywnego statusu po zakończeniu enumeracji radia.

Testy nie uzasadniają etykiety pełnego portu ani hardware PASS. Każdy
pozostały brak i kryterium sprawdzenia funkcji jest opisane w
`DRIVER-STATUS-v32.6.md` oraz audytach storage, wireless i GPU.

## Import i push z Termuxa

`tools/test-import.py`: **15 testów PASS** z lokalnym Gitem — pusty import,
powtórzenie bez zmian, committed edit/deletion, tryb executable, fallback do
manifestu v32.4.3, sześć usuniętych helperów, traversal/symlink, brak częściowych
zmian przy konflikcie oraz rollback po wstrzykniętym błędzie zapisu.
Testy importu są częścią `tools/test-ci.py` i obu workflow.

Niezależny test aktualnego całego skryptu Push: **13 scenariuszy PASS**.
Git był prawdziwy, remote był lokalnym bare repo, a gh był zastępczy.
Sprawdzono pusty remote, main, powtórzenie, fast-forward, lokalne commity,
rozbieżną gałąź, konflikt zmian, backup poza repo, błędne konto i SHA.
Poprawiona kontrola pełnej listy NUL działa również przy 5000 plików i
nazwach Unicode; kontrola outgoing history wykrywa prywatny plik także
wtedy, gdy kolejny niewypchnięty commit go usunął.

Nie wykonano publikacji ani logowania do GitHub podczas tych testów.
Źródła są przygotowane do uruchomienia dołączonego skryptu przez użytkownika.
Prawdziwy pierwszy build GitHub Actions pozostaje kolejnym etapem.
