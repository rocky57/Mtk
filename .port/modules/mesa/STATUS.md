# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-01b5529b`, `b458-70069cf`)**:
  - `fuv=817e00` (`RGB565: 847d00`) przeszło idealnie co do piksela — `sgx_nir`, USSE, interpolacja `vUv` i PBE działają w 100%; jedyny bloker to SA (`sa_secondary()` / `pds[1]`).
- **Zmieniono**:
  - `current/payload/mesa/build-mesa.sh` + `current/payload/home/mesa-gl.h`: dodano jednobootową macierz 4 wariantów SA (`sa=sa0/sa1/sa2/sa3`, cel `~1966e5`) rozróżnianych przez `uCol.a`: `sa0` baza, `sa1` alokacja 4-dwordowa w `pds[1]`, `sa2` `DOUTD` `sgx_frame.c` (`r2=0x18`, `bit25|kind<<22`), `sa3` `dst<<4`.
- **Oczekiwane na urządzeniu**: linia `[mesa-gl] verify ... sa=.../.../.../...` w `home.txt` wskazująca wariant dający `~1966e5`.
- **Następny krok**: commit → build CI → OTA → odczyt `sa=...` i wdrożenie wygrywającego wariantu.
