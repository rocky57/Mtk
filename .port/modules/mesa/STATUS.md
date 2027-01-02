# Mesa na PD10 — M12
Baza 3e8446c. Działająca ścieżka pozostaje synchroniczna i używa HOST_TILED.
Dodano diagnostykę na żądanie z ekranu SGX531 oraz pomiary od geometrii do potwierdzenia KMS.
Oczekiwane w sgx-performance.txt: sześć m12-summary, 210 wierszy M12 i end=DONE.
Analiza na hoście: python3 tools/pd10-mesa-perf.py sgx-performance.txt.
Pomiar na PD10 oczekuje na instalację i logi. Wyniki historyczne oraz etapy M13–M17 w PERF.md.
Następny krok wybierz po sprawdzeniu stabilności i porównaniu czasów scen.
Stan eksperymentów SA9 zachowany w git show 3e8446c:.port/modules/mesa/STATUS.md.
