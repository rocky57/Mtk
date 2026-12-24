# Modul: sgx_ta
- Etap: zaprogramowano prawdziwy `EUR_CR_VDM_CTRL_STREAM_BASE` (`0x0238U = bo_va + 0x10100U`) z pełnego `sgx531defs.h`, gotowy do buildu ARM i testu na PD10.
- Slowa kluczowe logow: sgx,ta,vdm,dpm,pds,bif,mte,usse,c2060000
- Ostatni dzialajacy punkt: `boot-510e80bb` (`b190-3810672`): Stage 6–9 **PASS**; `0x0218` okazał się `EUR_CR_TE_PSG` (`COMPLETEONTERMINATE` = `0x00400000`).
- Ostatnia zmiana: usunięto `TA_SCAN2` i błędny zapis do `0x0218`, wpisano `bo_va + 0x10100U` do `0x0238U` (z zerowaniem po ioctl) i dodano log `238/23c/dpm700/dpm724/dpm734` w `TA_REGS post`.
- Oczekiwane na urzadzeniu: `230=.../00410100/...` w `TA_REGS pre` oraz zmiana błędu `BIF=0000c020/00000000` (kolejny krok: konfiguracja `EUR_CR_DPM_TA_*` / `EUR_CR_TE_*` albo `TA_IRQ=1`).
- Nastepny krok: zbudować obraz ARM, uruchomić na PD10 i przeanalizować `sgx-stage6.txt` / `sgx-ta.txt`.
