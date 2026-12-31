# Plan kroku: mesa (boot-69a393ff)

- **Hipoteza**: `[sgx_ht]` potwierdziło poprawne `pds[0..2]` i `sa_va`, ale `fsc` (skompilowany USSE bez `sa_secondary`) daje `0000ff` zamiast `00ff00` (zamienione kanały / zły format wyjścia `o0` w `sgx_nir` / `sgx_compiler` lub `PA`), a `fsu` (z `sa_secondary`) daje `000000`.
- **Zakres**: `current/payload/mesa/build-mesa.sh` (`sgx_frame530.c` — wymiana testowa `pds[0] = clear_pds[0]` vs `sa_secondary` + zrzut 4 słów USSE z `p->code` przy `prog=0`), `Dockerfile.mesa` + `wrapper.sh.in` (`mesa-revision` 12 → 13).
- **Zmiana**: W `sgx_frame530.c` dla `pd10_pd < 3` dopisać pierwsze 4 słowa USSE z `sgxws_bo` dla `p->code`, żeby zobaczyć dokładne kodowanie instrukcji `fsc` i `prog=0` na SGX531.
- **Weryfikacja**: `python3 current/payload/mesa/test-mesa-build-policy.py`; na PD10 zrzut USSE w `home.txt` wskaże dokładną instrukcję różniącą SGX530 od SGX531.
