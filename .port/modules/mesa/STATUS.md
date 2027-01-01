# STATUS — mesa

- **Ostatnia zmiana:** W `current/payload/mesa/build-mesa.sh` (`sa_secondary()` w `sgx_frame530.c`) dodano prolog `phas.i #0, #0 [wait=7]`, zapis `limm pa[base+i]` (`0xfca00002u`) i epilog `nop [end]` (`cnt + 2` instrukcji), oraz przełącznik `SGX_SA_MODE=1..3` dla jednobootowej macierzy w `current/payload/home/mesa-gl.h` (`[mesa-gl] sa-matrix`).
- **Oczekiwany efekt:** `sa_secondary()` zapisuje `sa[9..12]`, `grad`/`fsc`/`fsu` przechodzą (`ok=1` w `home.txt`), a w razie dalszego failu `sa-matrix m1..m3` wskaże wariant (`sa` vs `p[1]=0` vs `rows=3`).
- **Następny krok:** Build/boot i sprawdzenie `[mesa-gl] verify` / `sa-matrix` w `home.txt` oraz `GPU_UI=1 DIRECT_KMS=1` w `sgx-nano-home.txt`.
