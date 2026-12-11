PD10 v30.3 - szybki patch na ukonczony v29.3.
Zachowuje ABI 5.19-rc4 -tabletos-nano-pd10-v29.2, poprawki PMIC/SD/dotyk i obrazy v29.3.
Obrazy w out-v30.3: display (diagnostyka), home-cpu (najpierw testuj ten), home-g2d (osobny eksperyment), sgx (tylko ID), safe.
USB CDC ACM: podlacz kabel i uruchom PD10-USB-capture.sh na Manjaro, jesli pojawia sie /dev/ttyACM0.
HOME nie wymaga karty SD. Zdjecia wczytuje z oznaczonej FAT32 karty po zakonczeniu zapisu logow i ponownym montowaniu read-only.
Zdjecia: na Manjaro z zainstalowanym python-pillow uruchom python3 Prepare-PD10-photos.py /sciezka/do/zdjec /sciezka/do/zamontowanej/karty . Nie formatuje karty. Nie nadpisuje istniejacych plikow. Max 128 zdjec; 1024x600 PPM, ok. 1.8 MB na zdjecie.
HOME: lewa polowa ekranu przelacza widzety/zdjecie, prawa wybiera nastepne zdjecie. Automatyczna zmiana co 30s. Dzialanie dotyku wymaga poprawnego GT827.
Kalendarz, Spotify, Chromecast, budzik audio, RTC/NTP i Wi-Fi nie sa jeszcze zintegrowane. Brak pelnej akceleracji OpenGL ES. G2D moze zawiesic magistrale; CPU HOME jest niezalezna opcja.
Zachowaj poprzedni obraz recovery; nie flashuj zadnej innej partycji. Skrypt nie flashuje automatycznie.

v30.3: MSDC1 explicit pinmux GPIO176-181 (MT6575 reference), bounded recovery after timeout, CFG readback, TX/response logs. No new power cycling. Start DISPLAY before HOME.
