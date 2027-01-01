# STATUS — mesa

- **Ostatnia zmiana:** W `current/payload/mesa/build-mesa.sh` (`sgx_frame530.c`) dodano `SGX_SA_MODE=1` (`pds[1]` b28 zamiast b29) i `SGX_SA_MODE=2` (`sa_alloc=2` w b18..21); w `current/payload/home/mesa-gl.h` rozszerzono `sa-matrix` o `m1` (`SGX_SA_MODE=1`), `m2` (`SGX_SA_MODE=2`) i `m3` (`SGX_DEBUG=nolit32`).
- **Oczekiwany efekt:** `[mesa-gl] sa-matrix m1=... m2=... m3=...` w `home.txt` wskaże, czy odblokowuje się przez bit 28 w `HT_OBJ_CTL`, większą alokację SA, czy `SGX_DEBUG=nolit32`.
- **Następny krok:** Build/boot i odczyt `[mesa-gl] sa-matrix` z `home.txt`.
