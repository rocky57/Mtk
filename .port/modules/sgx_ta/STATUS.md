# Modul: sgx_ta
- Etap: wdrożono `DPM_TA_ALLOC` (`0x0648`), `DPM_3D` (`0x064c`), `TE_TPCCONTROL_CLEAR` (`0x0224`) i odczyt `pds_pc`/`dpm70c`/`dpm710`/`dpm738` — gotowy do buildu ARM i testu na PD10.
- Slowa kluczowe logow: sgx,ta,vdm,dpm,pds,bif,mte,usse,c2060000
- Ostatni dzialajacy punkt: `boot-4b668347` (`b193-8917570`): Stage 6–9 **PASS**; wszystkie 18 rejestrów DPM/TE/MTE/VDM przyjęte, `clkstat=00184ad8`, błąd przesunął się na `BIF=0000c002/0001f000`.
- Ostatnia zmiana: w `pd10_sgx_ioctl_ta_submit()` dodano `0x0648=(798U<<16)`, `0x064c=(798U<<16)`, `0x0224=0x80000000U`, ich czyszczenie oraz rozszerzony log `TA_REGS post` (`pds_pc`, `dpm70c/710/738`).
- Oczekiwane na urzadzeniu: zniknięcie `BIF=0000c002/0001f000`, niezerowy `pds_pc` / `DPM_STAT` lub `TA_IRQ=1` (bez regresji Stage 6–9).
- Nastepny krok: zbudować obraz ARM, uruchomić na PD10 i przeanalizować `sgx-stage6.txt` / `sgx-ta.txt`.
