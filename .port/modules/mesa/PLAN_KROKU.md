# M12 — koszt klatki SGX531
Hipoteza: czas około 308 ms w finish_swap może obejmować przygotowanie zadania, blokujące ioctl lub GBM.
Zachowaj synchroniczny HOST_TILED i glFinish. Nie zmieniaj ABI ani domyślnego uruchomienia.
Mierz geometrię, oba przebiegi binningu, submit i jego elapsed_us oraz IRQ i BIF.
Połącz identyfikatorem frame wywołania GL, submity, eksport GBM, kolejkę i potwierdzenie PRIME.
TEST M12 w ekranie SGX uruchamia CLEAR, RECT, TEXTURE, STATIC_HOME, BUDDY, SHADE.
Każdy wariant ma własny clear, 5 klatek rozgrzewki i 30 pomiarów.
Zbadaj przerwanie dotykiem, alarmem, błędem GPU i utratą KMS.
Weryfikacja: tools/test-pd10-mesa-perf.py, kontrola jakości, kompilacja ARM, 210 klatek na PD10.
Porównaj mediany i P95, sprawdź obraz, określ pierwszy koszt wymagający poprawy.
Historia i kryteria promocji w PERF.md. Plan SA9 sprzed M12 w git show 3e8446c:.port/modules/mesa/PLAN_KROKU.md.
