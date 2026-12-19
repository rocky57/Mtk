# Modul: power
- Etap: Krok 1 wdrożony lokalnie (read-only status NCP1851, przed testem na PD10)
- Slowa kluczowe logow: battery,charger,pmic,mt6329,power_supply,usb,vbus,cpufreq,governor,wakelock,CHARGER,BATTERY
- Ostatni dzialajacy punkt: MT6329 4 szyny + `battery_status` i read-only NCP1851 (`STATUS=29`->`19` po ~15 s)
- Ostatnia zmiana: dodano `pd10_ncp1851_status()` w `pd10-ncp1851-health.h`, użyto jej w `charger_get()` (`pd10-aux-i2c.c`) oraz rozszerzono `test-ncp1851-health.py` o stany `0..15`, `CHG_EN=0/1` i rzeczywiste pary `0x04/0x51`, `0x19/0x51`, `0x29/0x51` (zero zapisów I2C).
- Oczekiwane na urzadzeniu: w `power.txt` i `/sys/class/power_supply/pd10-ncp1851/status` stan `STATE=2` (Safe Charge) raportuje `Charging`, a `STATE=0/1/7` `Not charging` zamiast `Unknown`.
- Nastepny krok: po teście Recovery przeanalizować zrzuty stock Androida (widoczne w katalogu roboczym: `idle/`, `cpu-load/`, `screen-off/`, `stopped/`) pod Krok 2 (bezpieczna obsługa watchdoga NCP1851 `WDTO_DIS`/kick lub CPUFreq/VPROC).
