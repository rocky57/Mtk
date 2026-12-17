# Plan 1 kroku (gpu)
- Hipoteza: Log pokazuje tylko archiwalny `pd10-sgx-v29` bez urządzenia DT i 2D `pd10-g2d-v30`; Stage-1 `pd10-sgx-probe` nie wystartował (obraz bez `PD10_SGX_PROBE=1`), a po jego włączeniu `pd10_sgx_probe_fn` zwróci `-EBUSY`, bo `clk-mt6575-pd10` (`unified.dts` `<0xc20c0300 0x104>`) ekskluzywnie rezerwuje `0xc20c0400..0xc20c0403` nakładające się na `"mmsys2"` (`<0xc20c0400 0x120>`).
- Zakres: `current/payload/module/pd10-sgx-probe.c` (`pd10_sgx_probe_fn`, linie 103-108) oraz sprawdzenie w `current/payload/module/test-sgx-policy.py`.
- Zmiana: Zastąpić ekskluzywne `devm_platform_ioremap_resource_byname(pdev, "mmsys2")` współdzielonym mapowaniem `platform_get_resource_byname(pdev, IORESOURCE_MEM, "mmsys2")` + `devm_ioremap(dev, res->start, resource_size(res))` (jak aliasy w `clk-mt6575-pd10.c`), zachowując ekskluzywne mapowanie `"sgx"` (`0xc2060000`).
- Weryfikacja:
  1. Host: `python3 current/payload/module/test-sgx-policy.py` oraz `python3 tools/pd10-quality.py`.
  2. Sprzęt (wyłącznie RAM Recovery zbudowane z `PD10_SGX_PROBE=1`): sprawdzić brak `-EBUSY` w `dmesg` oraz raport `/sys/bus/platform/devices/c2060000.gpu/sgx_info` i `PD10-Logs/sgx-probe.txt` (`MMIO_GATE=OK`, niezerowe `CORE_ID`/`CORE_REV`, `MM2_400`, `MM2_504`, `IRQ`).
