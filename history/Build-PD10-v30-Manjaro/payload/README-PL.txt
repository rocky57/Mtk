TabletOS Nano v30 - zintegrowany builder MT6575
================================================
Uruchom jako zwykly uzytkownik Manjaro:
  bash Build-PD10-v30-Manjaro.sh
Opcjonalnie JOBS=2. --self-test testuje pakowanie i regresje, --extract-only rozpakowuje.
Samodzielny skrypt: nie wymaga plikow v27/v28/v29 ani recznego nakladania zmian.
Tak jak w v29.2: rootless Podman (Debian bookworm), ten sam przypiety commit
5.19-rc4, ARM gcc, dziewiec modulow ladowanych etapowo, ramdisk, DTB, MTK Recovery.
W out/:
  recovery-pd10-nano-v30-display-EXPERIMENTAL.img  - diagnostyka LCD/PMIC/SD/USB/dotyku
  recovery-pd10-nano-v30-home-EXPERIMENTAL.img     - to samo + demo UI i test G2D
  recovery-pd10-nano-v30-sgx-EXPERIMENTAL.img      - oddzielny test ID/revision SGX531
  recovery-pd10-nano-v30-safe-EXPERIMENTAL.img     - bez ladowania eksperymentalnych modulow
  build-report.txt, SHA256SUMS, build.log (w katalogu roboczym), nano-home (ARM ELF)

Pierwszy test: DISPLAY, tylko RECOVERY / Download Only z poprzednim scatter.
Nie zaznaczaj BOOTIMG, PRELOADER, FORMAT ani Firmware Upgrade.
Uzywaj wylacznie kopii zapasowej karty FAT32, z PD10-LOG.OK w katalogu glownym.
Zachowane logi SD/UART/LCD/USB. Jezeli pojawi sie /dev/ttyACM0:
  bash PD10-USB-capture.sh /dev/ttyACM0

HOME: po zakonczonej diagnostyce SD (takze po jej niepowodzeniu) uruchamia
natywny renderer 1024x600. Test G2D: realne porownanie buforow RGB565 64x64,
copy i alpha osobno. Na dole ekranu CPU RENDERER, G2D COPY VERIFIED / CPU UI
lub G2D BLEND VERIFIED. To test kompozycji, nie gwarancja wzrostu wydajnosci.
Przy zawieszeniu MMIO/DMA nie ma gwarancji fallbacku - wroc do DISPLAY.
SGX: odczyt surowego ID i rewizji, brak DRM/EGL i renderowania 3D.
Nie uzywac SGX jako codziennego obrazu. Nie aktywowano alternatywnego genpd/M4U/ALSA.
MM2/G2D maja dodatkowe zegary i osobny DT; nie wlaczamy ich w DISPLAY/SAFE.
Brak dynamicznego power-off, pelnego IOMMU oraz potwierdzonego LARB3 restore.

UI na tym etapie jest lokalnym demo renderera (zegar, dzien/noc, karty statusu).
Nie ma jeszcze synchronizacji Google Calendar, Wi-Fi, Spotify, Chromecast,
zdjec, prawdziwego budzika, sterowania dotykiem UI ani glosowego. Nie ma
fikcyjnych danych. Czas bazuje na zegarze systemowym; brak gwarancji RTC/NTP.

Kompilacja kontrolna sterownikow na host 6.12 i testy CPU/pack przeszly.
Kompilacja ARM 5.19, rzeczywiste DTB, rozmiar Recovery (limit 6 MiB) i dzialanie
sprzetowe dopiero w builderze / na PD10. Brak automatycznego flashowania.
W razie bledu kompilacji przeslij build.log. Szczegoly: AUDIT.md i SOURCES.txt.
