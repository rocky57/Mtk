# Modul: power
- Etap: Krok 2 wdrożony lokalnie — opt-in obsługa watchdoga i profilu ładowania NCP1851 wg zrzutu PD10 `boot-c87b0018` (`CTRL1=4c/4e`, `CTRL2=23`, `IBAT_SET=66`, `MISC_SET=77`) (przed testem CI + PD10 OTA)
- Slowa kluczowe logow: battery,charger,pmic,mt6329,power_supply,usb,vbus,cpufreq,governor,wakelock,CHARGER,BATTERY,ncp1851
- Ostatni dzialajacy punkt: PD10 (`boot-419485f3`, `boot-e7f3ebe6`): odczyt NCP1851 działał, ale brak kicka watchdoga zostawiał POR defaults (`CTRL1=51 CTRL2=16 MISC_SET=2c`, ~100 mA Safe/Wait -> rozładowywanie baterii nawet przy `EXTERNAL=1`).
- Ostatnia zmiana: dodano `pd10_ncp1851_write_ok()` w `pd10-i2c-read-policy.h` (tylko 5 ścisłych par rejestr/wartość z `boot-c87b0018`), bramkę `charger_manage` (domyślnie `0`) w `i2c-mt6575-pd10.c`, `delayed_work` co 15 s (pomijany przy `VBAT_OV`/`TSD`) w `pd10-aux-i2c.c`, przekazanie `charger_manage=1` w `init` oraz 65 536 testów polityki w `test-ncp1851-health.py`.
- Oczekiwane na urzadzeniu: w `power-samples.txt` przy `EXTERNAL=1` utrzymuje się `STATE=4` (`CTRL1=4c CTRL2=23 IBAT_SET=66 MISC_SET=77`) i napięcie `MV` rośnie zamiast spadać.
- Nastepny krok: po potwierdzeniu ładowania na PD10 zająć się Krokiem 3 (auto-wygaszanie ekranu i redukcja ~12% CPU w idle z pollingu SDIO).
