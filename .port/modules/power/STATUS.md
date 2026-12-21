# Modul: power
- Etap: Krok 4 wdrożony lokalnie — odczyt ADC VBAT w `regulator-mt6329-pd10.c` mimo fałszywego `ro_baton_undet=1` przy `STATE=4` (naprawa `NO BATTERY`)
- Slowa kluczowe logow: battery,charger,pmic,mt6329,power_supply,usb,vbus,cpufreq,governor,wakelock,CHARGER,BATTERY,ncp1851
- Ostatni dzialajacy punkt: PD10 (`boot-ce73db51`): Krok 3 (`VBAT_SET=24` = `4.20 V`) zadziałał w 100% (`STATUS=48 STATE=4 VBAT_SNS=1d`, `status=Charging`), ale `ro_baton_undet` na pakiecie bez NTC ustawił `PRESENT=0` i zablokował pomiar ADC.
- Ostatnia zmiana: dodano override `current/payload/module/regulator-mt6329-pd10.c` (z bazy `v30.11`) z bezwarunkowym odczytem `pd10_battery_sample()` i helperem `pd10_mt6329_battery_present()` w `pd10-ncp1851-health.h` + testy i wpis w `Makefile`/`prepare.py`/`rebuild.sh`/`drivers.json`.
- Oczekiwane na urzadzeniu: w `power.txt`/`power-samples.txt` przy `STATE=4` (`VBAT_SET=24`) wraca `MV=xxxx PERCENT=xx EXTERNAL=1 PRESENT=1`, napięcie rośnie, a Nano Home pokazuje `~XX% X.XXV` + `CHG ACTIVE*`.
- Nastepny krok: po potwierdzeniu rosnącego `MV` i wskaźnika w Nano Home przejść do Kroku 5 (usunięcie `nohlt` / ARM `WFI` w idle + wygaszanie ekranu dla dłuższego czasu pracy na baterii).
