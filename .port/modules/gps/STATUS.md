# Modul: gps
- Etap: diagnostyka `soft_exchange()` + opóźniona macierz wdrożona (przed buildem CI + testem na PD10)
- Slowa kluczowe logow: gps,stpgps,mnl,nmea,pmtk,wmt,stp,118,187
- Ostatni dzialajacy punkt: PD10 (`boot-74ff4db9`): `gps-probe.txt` powstał, ale wszystkie `func_on=-1` i `reg_hw=0x0000` (nawet stały `0x80000000`); tylko `M2` zwróciło `func_off=0`.
- Ostatnia zmiana: przeniesiono `gps_probe_matrix()` do `service_loop()` (opóźnienie 8 s z `vhci` / 3 s bez `vhci`, tylko przy `!pending_len`); dodano `soft_last_err` (`stage/errno/tx/ack/t/l`) w `soft_exchange()`; ustawiono `M0_READ_HW` jako pierwszy test z pełnym sprawdzaniem zwrotów `write_reg`/`read_reg`.
- Oczekiwane na urzadzeniu: `M0_READ_HW` zwraca `reg_hw=0x8a11`, a kolejne testy raportują dokładny `func_on`/`err` bez blokowania `hci0` ani `wlan0`.
- Nastepny krok: commit + push -> build CI eMMC -> 1 boot na PD10 i odczyt `gps-probe.txt`.
