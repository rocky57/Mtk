PD10 v30.5: patch przyrostowy na ukonczony v30.4. Nie usuwa poprzednich obrazow.
SD: potwierdzone ustawienia fabrycznego PD10 (197 MHz, falling, drive 0), detektor karty GPIO163/PS[0], log surowego poziomu CD. Polaryzacja i fizyczne dzialanie wymagaja testu; nadal wymuszamy skan diagnostyczny. Zapasowy zegar 192 MHz i zmiany zboczy usuniete ze sciezki skanowania. VMCH reset zachowany.
HOME: licznik dotkniec, wspolrzedne i krzyzyk niezaleznie od SD. G2D i SGX pozostaja osobnymi eksperymentami.
Start display: recovery-pd10-nano-v30.5-display-EXPERIMENTAL.img. Potem home-cpu. Flashuj tylko Recovery; zachowaj poprzedni obraz. Nie ma automatycznego flashowania.
Brak gwarancji wykrycia SD, Wi-Fi, RTC, Spotify, Calendar, Chromecast, alarm audio, OpenGL ES. Kompilacja ARM i testy na PD10 pozostaja do wykonania.
