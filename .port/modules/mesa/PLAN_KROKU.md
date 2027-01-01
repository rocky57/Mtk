# Plan kroku: mesa (boot-01b5529b)

- **Hipoteza**: W `boot-01b5529b` (`b458-70069cf`) `fuv=817e00` (`RGB565: 847d00`) przeszło **idealnie co do piksela**, co dowodzi że kompilator `sgx_nir`, USSE i interpolacja `vUv` działają na SGX531 w 100%. Jedynym problemem jest ładowanie Secondary Attributes (`sa[sa_base..]`) w `sa_secondary()` / `pds[1]`.
- **Zakres**: `current/payload/mesa/build-mesa.sh` (`sgx_frame530.c`), `current/payload/home/mesa-gl.h` (`mesa_gl_verify`).
- **Macierz diagnostyczna w 1 boocie** (4 niezależne kwadraty `f_fsu` z `uCol=(0.1,0.4,0.9,1.0)` → cel `1966e5`, rozróżniane przez `n_sa=4,5,6,7` w `sa_secondary()`/`pds[1]`):
  1. `sa0` (`n_sa=4`): baza upstream (`ctrl=(cnt-1)|(base<<8)`, `pds[1]` bez zmian).
  2. `sa1` (`n_sa=5`): `pds[1]` alokacja SA w blokach 4-dwordowych (`DIV_ROUND_UP(sa_base+n_sa, 4) << 18` zamiast `/32 + 1`).
  3. `sa2` (`n_sa=6`): `DOUTD` `sgx_frame.c` (`r2=0x18`, `c=0, d=1`, `bit25 | kind<<22`) + `pds[1]` w blokach 4-dwordowych.
  4. `sa3` (`n_sa=7`): `DOUTD` z rejestrem docelowym w bitach `4..11` (`(cnt-1) | (base<<4)`) + `pds[1]` w blokach 4-dwordowych.
- **Weryfikacja**: `bash -n current/payload/mesa/build-mesa.sh`, `python3 current/payload/home/test-gpu-dl.py`; na PD10 w `home.txt` odczyt `sa0=.. sa1=.. sa2=.. sa3=..` — wariant dający `~1966e5` wskazuje dokładne bity SGX531.
