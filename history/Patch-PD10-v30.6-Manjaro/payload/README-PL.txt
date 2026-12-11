PD10 v30.6: patch przyrostowy na ukonczony v30.5. Nie usuwa poprzednich obrazow.
SD: potwierdzona polaryzacja CD w stock msdc_tasklet_card; CD=0 obecna, CD=1 niewykryta. Automatyczny polling, bez wymuszenia obecnosci. Odczyt PS i GPIO163 na zywo. Nie zmieniono zegara ani sily sygnalu. PMIC: dopuszczona wylacznie potwierdzona w stocku zmiana VGP 1,8->3,3 V w trybie SW; odczyt zwrotny selektora, pozostale blokady zachowane. Jesli HW=1, nadal odmowa. Wloz/wyjmij karte w trybie display po komunikacie SD LIVE; nie wyjmuj jesli zapis trwa. Po poznej detekcji uruchom ponownie z wlozona karta, aby przejsc standardowa diagnostyke.
HOME: status SD na ekranie, poprzedni test dotyku zachowany. G2D i SGX osobno.
Flashuj tylko Recovery; zachowaj poprzedni obraz. Brak automatycznego flashowania.
Brak gwarancji wykrycia SD, Wi-Fi, RTC, Spotify, Calendar, Chromecast, alarm audio, OpenGL ES. Kompilacja ARM i testy na PD10 pozostaja do wykonania.
