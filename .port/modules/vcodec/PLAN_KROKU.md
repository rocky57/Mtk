# Plan 1 kroku: vcodec (Etap 3b-mtx — 1-bootowa macierz diagnostyczna Vcodec/LARB0/LARB2/HW-JPEG/M4U/IRQ)
- Hipoteza: W jednym boocie na PD10 potrzebujemy pełnej, niezależnej macierzy testów (`VCODEC_MTX`), która bez wzajemnego wykluczania zweryfikuje jednocześnie: (1) wszystkie 12 zegarów + `LARB0`/`LARB2`, (2) pasywne sygnatury `JPG_DMA` (`0xc208e000`) i `JPG_CODEC` (`0xc209b000`), (3) pasywne sygnatury `VDEC`/`VENC`, (4) czystość 4 linii IRQ (`32/33/34/35`), (5) alokację DMA + tablicę stron M4U + parser SOF0.
- Zakres: `current/payload/module/pd10-vcodec-probe.c`, `.port/modules/vcodec/STATUS.md`.
- Zmiana: dodać w `pd10-vcodec-probe.c` funkcję `pd10_vcodec_run_matrix()` wypisującą 5 niezależnych, parsowalnych linii `VCODEC_MTX NAME=... OK=...` w `dmesg` oraz pole `MTX=1/1/1/1/1` w `vcodec_info` (bez zapisów MMIO — pełna zgodność z `test-vcodec-policy.py`).
- Weryfikacja lokalna: `python3 current/payload/module/test-vcodec-policy.py`, `python3 current/payload/module/test-vcodec-drv.py`, `git diff --check`.
- Weryfikacja na PD10: `vcodec-probe.txt` z `VCODEC_PROBE=3B` i 5 liniami `VCODEC_MTX NAME=... OK=...`.
