# Modul: gpu
- Etap: Etap 1 odblokowany (patch lokalny na host, przed testem Recovery)
- Slowa kluczowe logow: mali,gpu,drm,fbdev,egl,mesa,sgx,mmsys2,c2060000
- Ostatni dzialajacy punkt: G2D 2D COPY/BLEND PASS; MM1->MM2 i MM2AXI bit 2 aktywne w logu
- Ostatnia zmiana: `pd10-sgx-probe.c` mapuje `mmsys2` (`0xc20c0400`, `0x120`) wspoldzielonym `devm_ioremap()` zamiast ekskluzywnego `devm_platform_ioremap_resource_byname()` (usuwa konflikt `-EBUSY` z `clk-mt6575-pd10` `<0xc20c0300 0x104>`); dodano test regresji w `test-sgx-policy.py`.
- Oczekiwane na urzadzeniu: w RAM Recovery zbudowanym z `PD10_SGX_PROBE=1` brak `-EBUSY` w `dmesg` oraz odczyt `MMIO_GATE=OK`, niezerowych `CORE_ID`/`CORE_REV`, `MM2_400`, `MM2_504` i `IRQ` w `/sys/bus/platform/devices/c2060000.gpu/sgx_info` oraz `PD10-Logs/sgx-probe.txt`.
- Nastepny krok: zbudowac RAM Recovery z `PD10_SGX_PROBE=1`, uruchomic na PD10, zapisac log do `.port/modules/gpu/boot.log` i zweryfikowac wartosci `sgx_info` przed Etapem 2 (GDC/SYSRAM/IRQ).
