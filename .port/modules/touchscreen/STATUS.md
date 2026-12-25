# Modul: touchscreen
- Etap: wdrożono trwałą kalibrację na karcie SD + poprawiony fallback PD10 (gotowe do testu sprzętowego na PD10)
- Slowa kluczowe logow: touchscreen, GT827, touch-cal, SD TOUCH CAL, pd10-touch-cal
- Ostatni dzialajacy punkt: CAL PASS na PD10 (`0.01220 1.72486 -22.66723 0.57974 -0.02431 5.10212`), testy hostowe C+SD PASS
- Aktualny cel: zweryfikować na fizycznym PD10 (1. boot bez pliku -> kalibracja i zapis `pd10-touch-cal.conf` na SD z `PD10-LOG.OK`; 2. boot -> odczyt z SD bez kalibracji i poprawna prawa strona)
