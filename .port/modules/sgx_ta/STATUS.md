# Modul: sgx_ta
- Etap: wdrożono bezpieczny skan masek zapisu `TA_SCAN2` (`0x0204..0x0224`, wartością `0x00410100U`), gotowy do buildu ARM i testu na PD10.
- Slowa kluczowe logow: sgx,ta,vdm,dpm,pds,bif,mte,usse,c2060000
- Ostatni dzialajacy punkt: `boot-510e80bb` (`b190-3810672`): Stage 6–9 **PASS**; `0x0218` zamaskował `0x00410100` do `0x00400000` (wyrównanie 1 MiB), `BIF=0000c020/00000000`.
- Ostatnia zmiana: w `pd10_sgx_ioctl_ta_submit()` dodano bezpieczny skan *zapis `0x00410100` → odczyt → wyzeruj* dla `0x0204..0x0224` (logi `TA_SCAN2` / `TA_SCAN2B`, z pominięciem `0x0200` `TA_KICK`).
- Oczekiwane na urzadzeniu: wskazanie dokładnego offsetu w `0x0204..0x0224`, który zachowa młodsze bity `0x00410100` (`VDM_CTRL_STREAM_BASE`), bez regresji Stage 6–9.
- Nastepny krok: zbudować obraz ARM, uruchomić na PD10 i odczytać `TA_SCAN2` / `TA_SCAN2B` z `sgx-stage6.txt`.
