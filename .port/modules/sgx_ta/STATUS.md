# Modul: sgx_ta
- Etap: minimalny fix/test rejestrów DPM w `pd10-sgx-probe.c` (`0x0614=768`, `0x0628=768`, `0x0630=7` + odczyt `dpm614`/`dpm630` w `TA_REGS post:`), cofnięta ślepa macierz `s[2..6]` w `pd10-sgx-test.c`.
- Slowa kluczowe logow: sgx,ta,vdm,dpm,pds,bif,mte,usse,c2060000
- Ostatni dzialajacy punkt: `boot-312c938e` (`b217-3d4b804`): `CLIP_FULL` zmienił `mte_sig[0]` (`01816213` → `1f817c50`), `S0_F4C1` zawiesił TA (`ERR=110`), ale `dpm700/70c/710/724` wszystkie `00000000` i `POOL_NZ=0`.
- Ostatnia zmiana: kernel `pd10-sgx-probe.c` (zapis `EUR_CR_DPM_PDS_PAGE_THRESHOLD`, `EUR_CR_DPM_TA_GLOBAL_LIST`, `EUR_CR_DPM_STATE_CONTEXT_ID`).
- Oczekiwane na urzadzeniu: zobaczyć czy `dpm700`/`dpm724`/`bbox`/`POOL_NZ` ożyją po skonfigurowaniu progów i kontekstu DPM.
- Nastepny krok: zbudować obraz ARM, uruchomić na PD10 i sprawdzić `sgx-ta.txt` + `TA_REGS post:`.
