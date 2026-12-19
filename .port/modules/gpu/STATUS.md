# Modul: gpu
- Etap: Etap 1 — wdrożono stockową sekwencję zegara MFG (`0xc000706c` + `0xc20c0504=0x6`), przed testem Recovery na PD10
- Slowa kluczowe logow: mali,gpu,drm,fbdev,egl,mesa,sgx,mmsys2,c2060000
- Ostatni dzialajacy punkt: `pd10-sgx-probe` zbindowany na PD10 (`probe returned 0`, 5 bramek MM2 otwartych, `IRQ=31`, `MM2_400=0001000c`, brak `-EBUSY`), ale `MM2_504=00000000` zatrzymało bramkę (`MFG_CORE_CK_SEL_ZERO`).
- Ostatnia zmiana: na podstawie stockowego `pvrsrvkm.ko` z PD10 (`SGX rev 1.1.0`, `1.8@789263`) dodano `pd10_sgx_clk_sel_valid()` (`0x4`/`0x6`), zasób DT `"apmixed-mfg"` `<0xc000706c 0x2>` i `yecon,sgx-core-clk-sel = <0x6>;` w `unified.dts`, a w `pd10-sgx-probe.c` ustawianie bitów `0x0c00` w `0xc000706c` oraz tymczasowy zapis `0x6` do `MMSYS2+0x504` z `udelay(20)` i przywróceniem po odczycie rejestrów SGX531; rozszerzono `test-sgx-policy.py`.
- Oczekiwane na urzadzeniu: w RAM Recovery (`PD10_SGX_PROBE=1`) `PD10-Logs/sgx-probe.txt` z `APMIXED_706C_AFTER` mającym bity `0x0c00`, `MMSYS2_504` `00000000->00000006->00000000`, `MMIO_GATE=OK`, `MMIO_READ=1`, `VALID_ID=1` i niezerowymi `CORE_ID`/`CORE_REV` (rewizja `1.1.0`) bez zawieszenia AXI.
- Nastepny krok: zbudować RAM Recovery w Actions, uruchomić na PD10, wrzucić nowy `sgx-probe.txt` i po zaliczeniu Etapu 1 przejść do Etapu 2 (`SMI_LARB3` `0xc20c1070/74`, `SYSRAM` i `MFG_APB` GDC `0xc20c4000`).
