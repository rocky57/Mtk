# Modul: gpu
- Etap: Etap 1 odblokowany i podpiety do Recovery CI (przed testem na PD10)
- Slowa kluczowe logow: mali,gpu,drm,fbdev,egl,mesa,sgx,mmsys2,c2060000
- Ostatni dzialajacy punkt: G2D 2D COPY/BLEND PASS; MM1->MM2 i MM2AXI bit 2 aktywne w logu
- Ostatnia zmiana: `pd10-sgx-probe.c` mapuje `mmsys2` wspoldzielonym `devm_ioremap()` (usuwa `-EBUSY` z `clk-mt6575-pd10`); `wrapper.sh.in` przekazuje `PD10_SGX_PROBE` do `podman run` (z blokada na `recovery`); `build-recovery.yml` domyslnie buduje Recovery z `PD10_SGX_PROBE=1` (eMMC pozostaje bez `PD10_SGX_PROBE`).
- Oczekiwane na urzadzeniu: po wgraniu RAM Recovery z Actions brak `-EBUSY` w `dmesg` oraz odczyt `MMIO_GATE=OK`, `CORE_ID`/`CORE_REV`, `MM2_400`, `MM2_504` i `IRQ` w `/sys/bus/platform/devices/c2060000.gpu/sgx_info` i `PD10-Logs/sgx-probe.txt`.
- Nastepny krok: wypchnac branch/PR, pobrac artefakt z `PD10 Recovery (one IMG)`, uruchomic RAM Recovery na PD10 i zapisac log do `.port/modules/gpu/boot.log`.
