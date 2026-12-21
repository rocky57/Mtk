# Modul: power
- Etap: Krok 3 wdrożony lokalnie — odczyt i ustawienie `VBAT_SET (0x0E) = 0x24` (`4.200 V`) w NCP1851 zamiast POR `0x0C` (`3.600 V`)
- Slowa kluczowe logow: battery,charger,pmic,mt6329,power_supply,usb,vbus,cpufreq,governor,wakelock,CHARGER,BATTERY,ncp1851
- Ostatni dzialajacy punkt: PD10 (`boot-a2707a9a`): keepalive utrzymał `CTRL1=4c CTRL2=23 IBAT_SET=66 MISC_SET=77`, ale `VBAT_SET` na POR `3.60 V` trzymał `VBAT_SNS=3f` (`VRECHG_OK=1`) i pętlę `STATE=1/2` zamiast ładować powyżej `3.60 V`.
- Ostatnia zmiana: dopuszczono odczyt `0x0e` i dokładnie 1 wartość zapisu `0x0e=0x24` (`4.200 V`) w `pd10-i2c-read-policy.h`, wypisywanie `VBAT_SET=%02x` i zapis `0x0e=0x24` w `pd10-aux-i2c.c` oraz zaktualizowano testy `test-ncp1851-health.py` i `test-aux-policy.c`.
- Oczekiwane na urzadzeniu: w `power.txt`/`power-samples.txt` pojawia się `VBAT_SET=24`, `VBAT_SNS=1d` (`VRECHG_OK=0`), `STATE=4` (Full Charge) przy `EXTERNAL=1` i rosnące napięcie `MV`.
- Nastepny krok: po potwierdzeniu ładowania na PD10 przetestować w Kroku 4 usunięcie `nohlt` (ARM `WFI` w idle) i wygaszanie ekranu dla dłuższego czasu pracy na baterii.
