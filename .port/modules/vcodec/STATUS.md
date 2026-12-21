# Modul: vcodec
- Etap: Etap 1a wdrożony lokalnie — eksport 7 zweryfikowanych bramek zegarów MM1 dla VDEC/VENC/LARB2 (`65, 66, 67, 68, 69, 70, 134`) w `clk-mt6575-pd10.c` (przed Etapem 1b: opt-in probe MMIO `0xC2084000`/`0xC2085000`)
- Slowa kluczowe logow: vcodec,vdec,venc,mfv,m4u,larb2,c2084000,c2085000,mm10,irq
- Ostatni dzialajacy punkt: inwentaryzacja z `PD10-stock-root` (`mt6575_vcodec_kernel_driver.ko`: MMIO `0xC2084000/5000`, IRQ 113/114, MM1 zegary `65..70, 134`).
- Ostatnia zmiana: rozszerzono `clk-mt6575-pd10.c` (`g[33]`) o 7 pasywnych bramek zegarów `mt6575-pd10-vdec`/`venc`/`larb2*` (nie otwierają się bez konsumenta, zero ryzyka regresji).
- Oczekiwane na urzadzeniu: bezbłędny boot `clk-mt6575-pd10` z dostępnymi ID `65..70, 134` w drzewie zegarów.
- Nastepny krok: po potwierdzeniu Etapu 4f-3 GPU dodać Etap 1b `vcodec` (opt-in read-only probe `0xC208400C/10`, `0xC2085078`, `LARB2`).
