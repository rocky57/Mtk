# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-f67eaa44`, `b441-a12915a`)**:
  - `HT_RESET_REGS` wykluczyło rejestry `DMS_G1..G4`/`USE_G0`/`PDS_KICK_SZ`; `clr`, `rop` i `traw` (`DOUTT`) przechodzą, a wszystkie 5 testów z `tri->prog >= 0` (`rbl`, `grad`, `tex`, `fsc=0000ff`, `fsu=000000`) zawodzą.
- **Zmieniono**:
  - `current/payload/mesa/build-mesa.sh`: dodano jednorazowy zrzut `[sgx_ht] prog=... code=... psize=... sa_base=... n_sa=... sa_va=... pds=... sa0..3=...` w `sgx_frame530.c` dla pierwszych 6 obiektów `tri->prog >= 0`.
  - `current/payload/Dockerfile.mesa` + `current/wrapper.sh.in`: podbito `org.tabletos.pd10.mesa-revision` z `11` na `12`.
- **Oczekiwane na urządzeniu**: linie `[sgx_ht] prog=...` w `home.txt` jednoznacznie pokażą parametry skompilowanych shaderów i `sa_secondary()` na SGX531.
- **Następny krok**: commit → build CI → Full eMMC OTA → analiza `[sgx_ht]` w `home.txt` i docelowy fix w `sgx_frame530.c`.
