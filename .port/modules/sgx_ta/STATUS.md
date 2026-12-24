# Modul: sgx_ta
- Etap: naprawiono wyrównanie `pds_base`/`pds_va` do `0x0ff00000U` (`EUR_CR_PDS_EXEC_BASE_ADDR_MASK`), przywrócono `TA_STREAM` (`0x0238U = bo_va + 0x10100U`) oraz dodano warunek `EVENT_STATUS2 & 0x10U` (`TRIG_TA`) — gotowy do buildu ARM i testu na PD10.
- Slowa kluczowe logow: sgx,ta,vdm,dpm,pds,bif,mte,usse,c2060000
- Ostatni dzialajacy punkt: `boot-9befbe96` (`b196-6d5d93f`): z pustym `0xc0000000` **zero BIF fault (`BIF=00008000/00000000`)**, **`event2=00000010` (`TRIG_TA`)**, `clkstat=00000008`, readback `pds=00400000`; Stage 6–9 **PASS**.
- Ostatnia zmiana: w `pd10-sgx-test.c` zmieniono `plan.pds_base` i `ta.pds_va` na `bo.gpu_va & 0x0ff00000U`; w `pd10-sgx-probe.c` przywrócono `0x0238U = bo_va + 0x10100U` i dodano break na `ev2 & 0x10U`.
- Oczekiwane na urzadzeniu: zniknięcie `BIF=0000c002/0001f000` na pełnym `TA_STREAM`, poprawny start `TA_STATE_PDS` spod `0x00413000`, `dpm700..734` lub `TRIG_TA`/`TA_IRQ=1` (bez regresji Stage 6–9).
- Nastepny krok: zbudować obraz ARM, uruchomić na PD10 i sprawdzić `sgx-ta.txt` oraz `TA_REGS` w `kernel-boot.log`.
