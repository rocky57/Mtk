# Plan kroku: mesa (boot-f67eaa44)

- **Hipoteza**: `HT_RESET_REGS` wykluczyło rejestry `DMS_G1..G4`/`USE_G0`/`PDS_KICK_SZ`; `clr`, `rop` i `traw` (`DOUTT`) działają co do piksela, natomiast wszystkie 5 testów z `tri->prog >= 0` (`rbl`, `grad`, `tex`, `fsc=0000ff`, `fsu=000000`) zawodzą deterministycznie — czyli problem leży w słowach `sa_secondary()` / `pds[0..2]` albo w konkretnych instrukcjach USSE generowanych przez kompilator SGX530 na SGX531 rev `1.1.0`.
- **Zakres**: `current/payload/mesa/build-mesa.sh` (krótki zrzut diagnostyczny w `sgx_frame530.c` przy `tri->prog >= 0`), `current/payload/Dockerfile.mesa` + `current/wrapper.sh.in` (`mesa-revision` 11 → 12).
- **Zmiana**: W `sgx_frame530.c` (dla pierwszych 5 obiektów `tri->prog >= 0` w procesie) wypisać na `stderr` 1 linię: `prog=%d code=0x%x psize=%u sa_base=%u n_sa=%u pds=%08x/%08x/%08x sa0..3=%08x,%08x,%08x,%08x` + zrzut `p->code` (pierwsze 8 słów USSE z `sgxws_usse_upload` lub `pb`).
- **Weryfikacja**: `python3 current/payload/mesa/test-mesa-build-policy.py`; na PD10 zrzut w `home.txt` wskaże dokładnie, czy psuje się `sa_secondary()` (`DOUTD`), `pds[1]`, czy konkretna instrukcja USSE.
