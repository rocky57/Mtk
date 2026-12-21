# Modul: vcodec
- Etap: Inicjalizacja modułu `vcodec` — inwentaryzacja sprzętowa ze stockowego zrzutu `PD10-stock-root-20261218-010601-gD7w` (`mt6575_vcodec_kernel_driver.ko`, `mt6575_m4u.ko`, `libvcodecdrv.so`). Brak jeszcze kodu kernela Linux 5.19.
- Slowa kluczowe logow: vcodec,vdec,venc,mfv,m4u,larb2,c2084000,c2085000,mm10,irq
- Ostatni dzialajacy punkt: brak w Linux 5.19; zidentyfikowano ze stocku MMIO (`0xC2084000` / `0xC2085000`, `0xC208400C/10`, `0xC2085078`), zegary (`MM10_VDEC=65`, `MM10_VENC=66`, `SMI_LARB2=67..70,134`), przerwania (`IRQ 113` / SPI 81 i `IRQ 114` / SPI 82) oraz zależność od `mt6575_m4u.ko` (IRQ 107/109/111/122) i userspace `libvcodecdrv.so`/`libMtkOmxVdec.so`.
- Ostatnia zmiana: utworzono `.port/modules/vcodec/STATUS.md` i `.port/modules/vcodec/PLAN_KROKU.md`.
- Oczekiwane na urzadzeniu: po Etapie 1 (opcjonalny read-only probe zegarów + rejestrów statusu VDEC/VENC `0xC2084000`/`0xC2085000`) bezpieczny odczyt rejestrów bez zawieszenia magistrali i potwierdzenie mapy zegarów MM1/LARB2.
- Nastepny krok: najpierw dokończyć analizę logów GPU Etap 4f-2 + Power NCP1851 po bieżącym buildzie CI, a dla `vcodec` wykonać Etap 1 (eksport brakujących zegarów `MM10_VDEC`/`MM10_VENC`/`LARB2` w `clk-mt6575-pd10.c` + minimalny read-only probe MMIO).
