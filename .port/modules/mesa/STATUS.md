# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-69a393ff`, `b443-499f015`)**:
  - `[sgx_ht]` pokazało poprawne `pds[0..2]` i `sa_va`, ale `fsc` daje `0000ff` zamiast zielonego, a `fsu` daje `000000`.
- **Zmieniono**:
  - `current/payload/mesa/build-mesa.sh`: w `[sgx_ht]` dopisano zrzut 4 słów maszynowych USSE `u=...` z `c->usse_bo` dla `p->code`.
  - `current/payload/Dockerfile.mesa` + `current/wrapper.sh.in`: podbito `mesa-revision` z `12` na `13`.
- **Oczekiwane na urządzeniu**: `u=...` w `home.txt` wskaże różnicę instrukcji USSE między SGX530 a SGX531.
- **Następny krok**: commit → build CI → Full eMMC OTA → odczyt `u=...` w `home.txt`.
