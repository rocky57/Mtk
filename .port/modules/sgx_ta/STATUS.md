# Modul: sgx_ta
- Etap: wdrożono zapis `BIF_3D_REQ_BASE` (`0x0CAC`), `BIF_ZLS_REQ_BASE` (`0x0CB0`) oraz readback `0x0648`/`0x064c`/`0x0C90`/`0x0CAC` — gotowy do buildu ARM i testu na PD10.
- Slowa kluczowe logow: sgx,ta,vdm,dpm,pds,bif,mte,usse,c2060000
- Ostatni dzialajacy punkt: `boot-477b8e3b` (`b194-d10b280`): Stage 6–9 **PASS**; `pds_pc=0000000c`, `dpm738=00000001`, `BIF=0000c002/0001f000`.
- Ostatnia zmiana: w `pd10_sgx_ioctl_ta_submit()` ustawiono `SGX531_BIF_3D_REQ_BASE` (`0x0CAC`) i `SGX531_BIF_ZLS_REQ_BASE` (`0x0CB0`) na `args->request_base` (z zerowaniem w cleanup) i dopisano readback `648`/`64c`/`bif` do `TA_REGS pre6`.
- Oczekiwane na urzadzeniu: potwierdzenie readbacku `0x0C90`/`0x0CAC`/`0x0648`/`0x064c` oraz zniknięcie/przesunięcie `BIF=0000c002/0001f000` (bez regresji Stage 6–9).
- Nastepny krok: zbudować obraz ARM, uruchomić na PD10 i sprawdzić `sgx-ta.txt` oraz `TA_REGS` w `kernel-boot.log`.
