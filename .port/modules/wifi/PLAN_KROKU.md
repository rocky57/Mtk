# Plan 1 kroku: wifi (naprawa sprzętowego `SDIOIRQ` w `pd10-extra-mmc.c`)
- Hipoteza: `MMC_CAP_SDIO_IRQ` wyłączyło 10 ms polling `CCCR_INTx`, ale przerwania sprzętowe nie docierają do `wlan_mt6620` (`scan completion not confirmed - retry`), bo: (1) `pd10_hw_init():177` zeruje `SDC_CFG` `BIT(20)` (`SDIOIDE`), więc MSDC3 nie wykrywa przerwań na `DAT1`; (2) `exec_cmd():460` kasuje wszystkie bity `INT` włącznie z `BIT(1)` (`SDIOIRQ`); (3) `pd10_enable_sdio_irq():723` kasuje `INT` `BIT(1)` przy włączaniu.
- Zakres: `current/payload/module/pd10-extra-mmc.c`.
- Zmiana 1 (`:177`): ustawić `BIT(19)|BIT(20)` w `SDC_CFG` dla `h->sdio` (`SDIO` + `SDIOIDE`).
- Zmiana 2 (`:460`): w `exec_cmd()` nie kasować `BIT(1)` (`wr(h,INT,rd(h,INT)&~BIT(1));`).
- Zmiana 3 (`:723`): w `pd10_enable_sdio_irq()` nie kasować `INT` `BIT(1)` przy włączaniu (`change(h,INTEN,BIT(1),enable?BIT(1):0);`).
- Weryfikacja na PD10: `wlan0` łączy się z siecią (brak `scan completion not confirmed - retry`), logi SMB ruszają i prędkość pobierania rośnie powyżej ~100 KB/s.
