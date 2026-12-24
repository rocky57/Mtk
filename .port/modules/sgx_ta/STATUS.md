# Modul: sgx_ta
- Etap: wdrożono test podziału binarnego (`0xc0000000` TERMINATE-only w `bo+0x100fc`) + readback `use0`/`use10`/`pds` — gotowy do buildu ARM i testu na PD10.
- Slowa kluczowe logow: sgx,ta,vdm,dpm,pds,bif,mte,usse,c2060000
- Ostatni dzialajacy punkt: `boot-76c7b5e0` (`b195-279ea7c`): Stage 6–9 **PASS**; readback `648=031e0000`, `64c=031e0000`, `bif=00400000/00400000`, `pds_pc=0000000c`, `BIF=0000c002/0001f000`.
- Ostatnia zmiana: w `pd10_sgx_ioctl_ta_submit()` wpisano `0xc0000000U` pod `bo_cpu + 0x100fcU` i tymczasowo skierowano `EUR_CR_VDM_CTRL_STREAM_BASE` (`0x0238U`) na `bo_va + 0x100fcU`; w `TA_REGS post` dopisano `use=%08x/%08x pds=%08x`.
- Oczekiwane na urzadzeniu: jeśli `BIF=0000c002/0001f000` zniknie (`TA_IRQ=1` lub `pds_pc=0`), winny jest `TA_STREAM`/`TA_STATE_PDS`; jeśli zostanie, winny jest start VDM/DPM/TE.
- Nastepny krok: zbudować obraz ARM, uruchomić na PD10 i rozstrzygnąć winowajcę w `sgx-ta.txt` / `kernel-boot.log`.
