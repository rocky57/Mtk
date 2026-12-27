# Modul: wifi
- Etap: Naprawa sprzętowego `SDIOIRQ` (`SDIOIDE` + ochrona `INT[1]`) oraz timeoutu `sync` eksportu logów SD
- Slowa kluczowe logow: wlan,sdio,c1240000,mt6620,SDIO3 hardware IRQ,OID Timeout,SD KERNEL LOG V1
- Ostatni dzialajacy punkt: PD10 (`wlan0` z pollingiem ~100 KiB/s; sprzętowe IRQ włączone ale nie docierało bez `SDIOIDE`).
- Ostatnia zmiana: w `pd10-extra-mmc.c` włączono `SDIOIDE` (`BIT(20)` w `SDC_CFG`) i usunięto kasowanie `INT[1]` w `exec_cmd()` oraz `pd10_enable_sdio_irq()`; w `usb-storage.sh` zwiększono timeout `sync` przy eksporcie logów SD z 15 s do 45 s.
- Oczekiwane na urzadzeniu: połączenie `wlan0` (brak `OID Timeout` / `scan completion not confirmed`), szybsze pobieranie (>100 KiB/s) oraz `SD KERNEL LOG V1 SAVED`.
- Nastepny krok: commit + push -> build CI -> test na PD10.
