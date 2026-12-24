# Modul: sgx_ta
- Etap: wdrożono patch diagnostyczny `TA_SUBMIT` (rejestry bazowe z `libsrv_init.asm` + zrzut `TA_REGS` przed `TA_KICK`), gotowy do buildu ARM i testu na PD10.
- Slowa kluczowe logow: sgx,ta,vdm,dpm,pds,bif,mte,usse,c2060000
- Ostatni dzialajacy punkt: `boot-ec5551e5` (`b188-099cef0`): Stage 6–9 **PASS** (`HOST_BINNING`), `TA_SUBMIT=FAIL ERRNO=5 BIF=0000c020/00000000`.
- Ostatnia zmiana: w `pd10_sgx_ioctl_ta_submit()` dopisano rejestry `0x04e8=0x100`, `0x0804=0xffff`, `0x0a00=0x7c000`, `0x0a6c=1`, `0x0abc=0x40`, `0x0b30=0x100` oraz logi `TA_REGS pre` (`0x0200..0x023c`) i `TA_REGS pre6` (`0x0600..0x063c`).
- Oczekiwane na urzadzeniu: zrzut aktualnych rejestrów VDM/DPM w `sgx-stage6.txt` oraz brak regresji w Stage 6–9.
- Nastepny krok: zbudować obraz ARM, uruchomić na PD10 i przeanalizować `TA_REGS` oraz `BIF_INT_STAT` w `sgx-stage6.txt` / `sgx-ta.txt`.
