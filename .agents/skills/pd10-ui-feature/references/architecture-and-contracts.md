# Architektura UI, NanoNet i kontrakty funkcji PD10

## 1. Mapa aktywnych źródeł (`current/payload/`)

| Obszar | Pliki źródłowe | Rola i sposób budowania |
| --- | --- | --- |
| **Nano Home (UI 1024×600)** | `home/nano-home.c`, `home/alarm-touch-ui.h`, `home/clock-touch-ui.h`, `home/music-ui.h`, `home/wifi-ui.h`, `home/wifi-backend.h`, `home/hardware-keys.h`, `home/hardware-key-policy.h`, `home/touch-filter.h`, `home/glyphs.h` | Statyczny binary ARM (`rebuild.sh` kompiluje `home/nano-home.c` z `-static -Os -Wall -Wextra -Werror`, framebuffer `/dev/fb0` RGB565 + opcjonalny 2D G2D). |
| **NanoNet (sieć, panel LAN, budzik, API)** | `nanonet/nano-net.c`, `nanonet/tls.h`, `nanonet/rtc-sync.h`, `nanonet/music-native.h`, `nanonet/music-json.h` | Statyczny binary ARM z `mbedTLS` (`build-nanonet.sh`). Obsługuje panel HTTP w sieci lokalnej, harmonogram budzika, synchronizację RTC, pogodę/kalendarz, Spotify/Cast i workery sieciowe. |
| **Media / PCM** | `media/pd10-media.c`, `media/pd10-pcm-resample.h`, `media/pd10-photo.h`, `media/pd10-audio-diagnostics.h` | Statyczny binary ARM dekodera MP3/obrazów i obsługi PCM z blokadą jednego właściciela. |
| **Init i własność SD** | `init`, `usb-storage.sh`, `network/wifi-service.sh`, `media-worker.sh` | BusyBox `sh`. Wyłącznym właścicielem `/mnt/logcard` jest `usb-storage.sh`. |

## 2. Typowe wzorce nowych funkcjonalności

### A. Nowy panel lub kontrolka w Nano Home (`home/`)
* Wydziel logikę geometrii i hit-testów do dedykowanego nagłówka `home/<funkcja>-ui.h`
  (wzoruj się na `alarm-touch-ui.h` lub `clock-touch-ui.h`), aby można było ją
  testować bezpośrednio na hoście w Pythonie + C bez `/dev/fb0`.
* Stan asynchronicznych akcji wymieniaj z workerem przez atomowe pliki w
  `/run/pd10/<funkcja>-status.txt` (`tmp` + `mv`) i pliki żądań z obsługą
  zabezpieczenia przed nakładaniem żądań.

### B. Zapis logów do lokalizacji sieciowej (HTTP/WebDAV/LAN) lub push logów do Git
* **Transport:** użyj istniejącego `mbedTLS`/HTTP z `nanonet/tls.h` i `nano-net.c`
  zamiast dodawać `curl`/`git`/`openssh` (oszczędność miejsca w Recovery ≤ 6 MiB).
  * Dla **Git (np. GitHub)**: pojedyncze żądanie `PUT /repos/{owner}/{repo}/contents/{path}`
    (payload base64 z `message` + `content`, nagłówek `Authorization: Bearer <token>`)
    lub Gist API `POST /gists` — działa na istniejącym TLS bez narzędzi `git`.
  * Dla **lokalizacji sieciowej LAN**: `HTTP/HTTPS PUT/POST` (np. prosty serwer
    odbiorczy lub WebDAV) z twardym timeoutem połączenia/odczytu i limitem rozmiaru.
* **Bezpieczeństwo danych:**
  * Wysyłaj wyłącznie pliki ze **sztywnej białej listy niesekretnych logów**
    (np. `kernel-boot.log`, `pstore-previous.txt`, `sgx-probe.txt`, `power.txt`,
    `driver-status.txt`, `stages.txt`, `audio-test*.txt`).
  * **Bezwzględny zakaz** dołączania plików z sekretami (`nano-home.conf`,
    `spotify-token`, `wpa_supplicant.conf`, kluczy/tokenów PAT, prywatnych URL ICS)
    oraz podążania za symlinkami.
  * Token/poświadczenia konfiguruj z panelu LAN (za istniejącym PIN/CSRF/Origin)
    i zapisuj wyłącznie przy `PD10_EMMC_STATE=rw` z trybem `0600`; w Recovery RAM
    przechowuj wyłącznie w tmpfs i wyraźnie zaznacz w UI, że ustawienie jest tymczasowe.
* **Izolacja:** uruchom wysyłkę w oddzielnym procesie potomnym (maks. 1 naraz,
  deadline monotoniczny np. 15–30 s, `waitpid`, sprzątanie plików tymczasowych),
  aby awaria sieci lub wolny serwer nigdy nie zablokowały budzika ani odświeżania UI.

### C. Zmiany w budziku / harmonogramie
* Budzik offline działa bez Wi-Fi, SD i NTP (wymaga jedynie wiarygodnego czasu
  z RTC lub ręcznego ustawienia; stan niezweryfikowanego zegara raportuj jako błąd).
* Alarm zawsze wywłaszcza MP3 i TEST SOUND przez wspólną blokadę PCM, obsługuje
  `EBUSY`, `retry`, `STOP`, drzemkę i restart bez pozostawiania osieroconej blokady.

## 3. Obowiązkowa lista kontrolna przed zakończeniem
* [ ] Brak blokowania pętli `nano-home` ani harmonogramu budzika przez sieć/I/O.
* [ ] Brak sekretów (hasła, PIN, PAT, OAuth, prywatny ICS) w logach, statusach i repo.
* [ ] Zgodność hit-testów dotyku z rendererem + zawijanie UTF-8 + tryby DAY/NIGHT/AUTO.
* [ ] Brak bezpośredniego montowania/zapisu na `/mnt/logcard` poza `usb-storage.sh`.
* [ ] Testy hosta (GCC i Clang, w tym przypadki negatywne) + `python3 tools/pd10-quality.py`.
* [ ] Brak przekroczenia limitu obrazu Recovery (`6 291 456 B`) przy buildzie ARM.
