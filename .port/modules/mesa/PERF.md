# PD10 SGX531 — pomiary i historia

## Procedura M12

Na dziennym pulpicie GPU bez pokazu zdjęć i odtwarzania wideo otwórz Ustawienia → Grafika GPU (SGX531) → TEST M12. Test zajmuje ekran. Najpierw wyświetla jednolite tło, prostokąt i teksturę, potem pulpit, Buddy i belkę. Dotknięcie przerywa pomiar. Alarm i wygaszenie ekranu mają pierwszeństwo. Poczekaj na powrót zwykłego pulpitu. Wyeksportuj sgx-performance.txt, home.txt, sgx-nano-home.txt, sgx-kms.txt, kernel-boot.log i build-tag.txt z tego samego uruchomienia.

W Codex uruchom `python3 tools/pd10-mesa-perf.py sgx-performance.txt`. Preferuj SMB. Pełny obraz dodaje plik do eksportu SD. Starszy eksport SD obcina home.txt do pierwszych 64 KiB. Kopia raportu w home.txt może być niepełna. Parser ocenia ostatni jawnie uruchomiony test. Dla każdej sceny odrzuca 5 klatek rozgrzewki, ocenia 30 potwierdzonych klatek i sumuje wiele submitów tej samej klatki. Ostatni pomiar musi zawierać 210 kolejnych potwierdzeń, 6 podsumowań w logu i end=DONE. Braki, błędy IRQ, BIF, GL albo ioctl unieważniają wniosek o poprawie. Potwierdź też obraz na ekranie. Potwierdzenie KMS samo nie weryfikuje pikseli.

- period_us mierzy odstęp między obsłużonymi potwierdzeniami PRIME, latency_us od początku przygotowania klatki do obsługi potwierdzenia. FPS wynika z sumy okresów. P95 to 29. uporządkowana próbka z 30.
- prepare_us mierzy pracę rodzica, draw_us obejmuje pracę kompozytora przed kończeniem klatki. finish_swap_us zawiera gl_finish_us, egl_swap_us, gbm_lock_us i gbm_fd_us. kms_queue_us kończy się przy przyjęciu bufora przez KMS.
- geom_us obejmuje draw_vbo i draw_flush. bin_us obejmuje obliczanie liczby wpisów i wypełnianie list kafelków. ioctl_us zawiera kernel_us z SUBMIT_JOB, w tym oczekiwanie na IRQ. Te czasy mogą leżeć wewnątrz draw lub finish. Nie dodawaj ich do czasu klatki. Do oddzielenia czasu samego GPU potrzebny jest odrębny pomiar w kernelu.
- draws liczy glDrawArrays, switches obejmuje pierwsze związanie programu i kolejne zmiany w klatce. programs to suma rozmiarów tablic programów zadań. tiles liczy kafelki, entries zawiera też clear. BIF ma maskę błędów 0x3fff. Sam bit 0x8000 jest poprawny.
- Każda klatka zaczyna się od clear. Test zachowuje jeden kontekst, powierzchnię, synchronizację i normalną ścieżkę KMS. Czas pulpitu i faza Buddy są kontrolowane. Widżety sieciowe mogą zmienić dane, a diagnostyka dokłada koszt logowania. Powtarzaj porównania w takich samych warunkach.

## Kolejne etapy według wyników M12

| Etap | Zmiana | Warunek przejścia |
| --- | --- | --- |
| M12 | Profilowanie sześciu scen | kompletne logi i weryfikacja obrazu |
| M13 | Negocjowane zadania asynchroniczne DRM, do dwóch klatek, wait_seq, obsługa błędów i retencja BO | starszy moduł działa synchronicznie, glFinish pozostaje do potwierdzenia synchronizacji renderowania i KMS |
| M14 | Sprzętowy TA od 64×64 przez wiele trójkątów i tekstury do 1024×600 | BAD_PIXELS=0, porównanie ze ścieżką HOST_TILED |
| M15 | FBO, ponowne próbkowanie bez CPU, pamięć podręczna tła, warstwy i grupowanie w kolejności mieszania | poprawne unieważnianie bufora po zmianie zawartości i powrocie z uśpienia, dopiero potem zmiana okresu Buddy z 75 ms |
| M16 | SA9, PDS, DOUTD, iteratory, gradient, tekstury i blending | zachowany mode 7, poprawne odczyty przy dwóch drawach i zmianie klatek |
| M17 | GEM, GBM, restart EGL, obsługa timeoutów i test długotrwały | stabilny pulpit, belka, multimedia, restarty bez narastania pamięci |

Każdy etap osobnym wycofywalnym patchem. Najpierw usuń potwierdzony największy koszt lub błąd stabilności. Przed promocją wymagane są poprawne piksele i co najmniej 1000 klatek bez BIF, timeoutu i regresji, ze zmierzoną poprawą względem bazy. Cele to 15 FPS, następnie 30 FPS. Macierz M12 nie zastępuje testu długotrwałego.

## Historia

- b226-db4f405, boot-0ee3841c — TA → 3D → PBE 64×64, BAD_PIXELS=0. Szczegóły w sgx_ta/STATUS.md.
- Starsze pomiary użytkownika — 2,83 FPS, Buddy około 352 ms do kolejki, w tym około 308 ms finish_swap. Brak podziału czasu i pewnego powiązania wszystkich logów z SHA. To punkt orientacyjny.
- 3e8446c — baza eMMC i Mesa z podziałem finish_swap. M12 oczekuje na logi urządzenia.
